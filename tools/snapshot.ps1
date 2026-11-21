# SPDX-License-Identifier: MIT
# Asks the running game (LE1, Halcyon's renderer) for eye snapshots and waits for them.
#
# Writes %LOCALAPPDATA%\MEVR\snapshot.request; the host polls it once a second, captures what each
# eye shows on the next headset frame and writes, in %LOCALAPPDATA%\MEVR\snapshots:
#   <stamp>-left.png, <stamp>-right.png   what each eye shows (world + HUD panel + reticle + wheel + menu)
#   <stamp>-left-world.png, ...           the world layer alone (when a quad was drawn over it)
#   <stamp>-hud.png, -wheel.png, -menu.png the quad layers on their own
#   <stamp>-spectator.png                 the spectator camera's 16:9 picture, while it runs (research/49)
#   <stamp>.json                          head, controllers, aim ray, the mod's arm IK / weapon state
#   <stamp>-left-depth.png, -right-depth.png, depth\<stamp>.json
#                                         with [Stereo] submitDepth = 1 (research/78) and depth on that frame: each eye's
#                                         SUBMITTED depth (log grey, near bright) and how its edges sit on the colour's
#                                         (best shift, 0 0 when aligned); written a few frames after the JSON
# The JSON is written last, so this script waits for it. Prints the paths it finds.
#
#   tools/snapshot.ps1                         one snapshot now
#   tools/snapshot.ps1 -Count 5 -Interval 0.5  five, half a second apart
#   tools/snapshot.ps1 -Delay 3 -Tag aim       one in three seconds, "-aim" in the file names
#   tools/snapshot.ps1 -FirstPerson on -Delay 2 -Tag firstperson  LE2/LE3 renderer control, then capture
#   tools/snapshot.ps1 -FirstPerson status                      report current renderer/hook state
#   tools/snapshot.ps1 -Spectator              the spectator's still too: turns the camera on through the console
#                                              (mevr spectator on) if [Spectator] enabled = 0, and warns if it's missing
param(
    [int]$Count = 1,
    [double]$Interval = 1.0,
    [double]$Delay = 0.0,
    [string]$Tag = '',
    [int]$TimeoutSeconds = 0,
    [switch]$Spectator,
    [ValidateSet('on', 'off', 'status')]
    [string]$FirstPerson
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"

if ($Spectator) {
    # Turned on through the console (the mod's override, until [Spectator] enabled changes); a second for the capture to
    # spawn and render. Turning it on twice is harmless.
    & "$PSScriptRoot\console.ps1" 'mevr spectator on' | Out-Host
    if ($Delay -lt 2.0) { $Delay = 2.0 }
}

$dir = Join-Path $MevrDataDir 'snapshots'
$since = Get-Date
$text = "count=$Count interval=$Interval delay=$Delay"
if ($Tag) { $text += " tag=$Tag" }
if ($FirstPerson) { $text += " firstperson=$FirstPerson" }
$request = Write-MevrRequest 'snapshot.request' $text
Write-Host "Requested: $text ($request)"

if ($TimeoutSeconds -le 0) { $TimeoutSeconds = [int](15 + $Delay + $Count * ($Interval + 3)) }
$deadline = $since.AddSeconds($TimeoutSeconds)
$found = @()
while ((Get-Date) -lt $deadline -and $found.Count -lt $Count) {
    Start-Sleep -Milliseconds 500
    if (Test-Path $dir) {
        $found = @(Get-ChildItem -LiteralPath $dir -Filter '*.json' | Where-Object { $_.LastWriteTime -ge $since } |
            Sort-Object LastWriteTime)
    }
}
if (Test-Path $request) {
    Write-Warning "The game hasn't picked up the request (is it running with the host ASI deployed?)"
}
if ($found.Count -lt $Count) {
    $status = Get-MevrTestLoopStatus
    if ($status -and -not $status.framesRunning) {
        Write-Warning 'No headset frames are running (VR session stopped: headset asleep or not started?)'
    }
    Write-Warning "Got $($found.Count) of $Count snapshots within $TimeoutSeconds s"
}
$controlFailures = 0
foreach ($json in $found) {
    $meta = Get-Content -Raw -LiteralPath $json.FullName | ConvertFrom-Json
    Write-Host ''
    Write-Host $json.FullName
    foreach ($file in $meta.files) { Write-Host "  $(Join-Path $dir $file)" }
    if ($FirstPerson) {
        if (-not $meta.firstPerson) {
            Write-Warning 'The snapshot host did not report first-person control (older host).'
            $controlFailures++
        } else {
            Write-Host ($meta.firstPerson | ConvertTo-Json -Compress)
            if ($FirstPerson -ne 'status' -and
                (-not $meta.firstPerson.controlSupported -or $meta.firstPerson.result -ne 'applied' -or
                 $meta.firstPerson.actualEnabled -ne ($FirstPerson -eq 'on'))) {
                Write-Warning 'The requested first-person renderer flag was not applied.'
                $controlFailures++
            }
        }
    }
    foreach ($problem in $meta.errors) { Write-Warning "  $problem" }
    if ($meta.depthLayer -and $meta.depthLayer.submitted -gt 0) {
        # research/78: the depth layer's own images, a few frames after the snapshot (absent when that frame had no depth)
        $depthJson = Join-Path $dir "depth\$($meta.stamp).json"
        $wait = (Get-Date).AddSeconds(8)
        while (-not (Test-Path -LiteralPath $depthJson) -and (Get-Date) -lt $wait) { Start-Sleep -Milliseconds 250 }
        if (Test-Path -LiteralPath $depthJson) {
            $depth = Get-Content -Raw -LiteralPath $depthJson | ConvertFrom-Json
            foreach ($eye in $depth.eyes) {
                if ($eye.file) { Write-Host "  $(Join-Path $dir $eye.file)" }
                $a = $eye.alignment
                if ($a.valid) {
                    $verdict = if ($a.dx -eq 0 -and $a.dy -eq 0) { 'aligned' } else { 'OFF the colour' }
                    Write-Host ("  {0} depth: best shift ({1}, {2}), score {3} (at 0: {4}), {5} depth edges: {6}" -f $eye.eye, $a.dx,
                        $a.dy, $a.bestScore, $a.scoreAtZero, $a.depthEdges, $verdict)
                } else {
                    Write-Host "  $($eye.eye) depth: alignment not measured ($($a.depthEdges) depth edges)"
                }
            }
            foreach ($problem in $depth.errors) { Write-Warning "  depth: $problem" }
        } else {
            Write-Host "  depth layer: last frame '$($meta.depthLayer.last)'; no depth images for this snapshot"
        }
    }
    if ($Spectator -and -not ($meta.files | Where-Object { $_ -like '*-spectator.png' })) {
        $why = if ($meta.spectator) { $meta.spectator.state } else { 'the host has no spectator (older than HostServices v24?)' }
        Write-Warning "  No spectator picture: $why"
    }
}
if ($found.Count -lt $Count -or $controlFailures -gt 0) { exit 1 }

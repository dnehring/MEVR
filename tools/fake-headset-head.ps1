# SPDX-License-Identifier: MIT
# Our fake headset's head (research/125 "The head through SteamVR"): tells the mevrfake driver to play a pose recording's
# head, so SteamVR's own tracking moves as with a real head (its prediction, the compositor, every app that asks SteamVR).
# The mod's replay then runs without its own head: tools/replay.ps1 -Path <same file> -Loop -NoHead [-Inputs] keeps the
# recorded hands, sticks and buttons.
#
#   tools/fake-headset-head.ps1 -Path <file.mevrrec> [-Once]   play it (looping unless -Once)
#   tools/fake-headset-head.ps1 -Stop                           the still head again
#
# Only with tools/fake-headset.ps1 -On -Driver mevrfake; the driver takes the request within 250 ms and says so in
# %LOCALAPPDATA%\MEVR\fake-headset\driver.log ("head: playing ...").
param([string]$Path = '', [switch]$Once, [switch]$Stop)
$ErrorActionPreference = 'Stop'
$dir = Join-Path $env:LOCALAPPDATA 'MEVR\fake-headset'
New-Item -ItemType Directory -Force -Path $dir | Out-Null
if ($Stop) {
    $text = 'stop'
} else {
    if (-not $Path) { throw 'give -Path <file.mevrrec> or -Stop' }
    $full = (Resolve-Path -LiteralPath $Path).Path
    $text = $full + $(if ($Once) { "`nonce" } else { '' })
}
# Written aside and moved in, so the driver never reads half a file.
$tmp = Join-Path $dir 'head.request.tmp'
[IO.File]::WriteAllText($tmp, $text, (New-Object Text.UTF8Encoding($false)))
Move-Item -LiteralPath $tmp -Destination (Join-Path $dir 'head.request') -Force
"Requested: head $($text -replace "`n", ' ')"

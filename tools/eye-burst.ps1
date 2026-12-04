# SPDX-License-Identifier: MIT
# A burst of eye snapshots from the running game, judged for a picture problem in ONE eye only (research/112): tools/snapshot.ps1
# -Count N -Interval s (the host's test loop answers snapshot.request on all three games: plugin/TestLoop.cpp, ticked by
# plugin/Halcyon.cpp on LE1, HalcyonLe2.cpp on LE2, HalcyonLe3.cpp on LE3, the eye images taken through the session functions
# HalcyonBridge.cpp / HalcyonSequelBridge.cpp wrap), then tools/eye-pair-check.py on the snapshots that came (by their tag).
# Hold the head still meanwhile (the fake headset does; frames where it moved are dropped by the check). -Interval is a least
# spacing: the host writes every layer of a snapshot as a PNG, so on ME2 at the owner's eye size they come 2.5-6 s apart.
#
#   tools\eye-burst.ps1 [-Count 8] [-Interval 0.25] [-Tag x] [-Out <folder>] [-Json <file>] [-Layer composed|world] [-Holder <you>]
#                       [-HeadDeg 0.25] [-HeadMm 3]
#
# The request reaches whatever game runs, another session's too: with -Holder, nothing is requested unless the run lock
# (%LOCALAPPDATA%\MEVR\game-run.lock) is free or yours (the sequels' runners pass theirs).
# -Out   where eyes.json (the check's whole result) and eyes.txt (its lines, and snapshot.ps1's) go; default
#        %LOCALAPPDATA%\MEVR\eyes\<time>-eyes[-<tag>]. -Json names the JSON file instead (its .txt beside it).
# Prints one line, "eyes: <verdict> (...) | n of m snapshots | change L a R b (xr)", and exits 0 clean, 1 a finding, 2 unusable
# (fewer than 3 snapshots came or the head moved; no game answering is unusable too). The snapshots stay in the snapshots folder
# (eyes.json lists them). A development build answers request files; a players' build only with [Debug] requests = 1.
param(
    [ValidateRange(2, 64)][int]$Count = 8,
    [ValidateRange(0.0, 10.0)][double]$Interval = 0.25,
    [ValidatePattern('^[A-Za-z0-9_-]*$')][string]$Tag = '',
    [string]$Out = '',
    [string]$Json = '',
    [ValidateSet('composed', 'world')][string]$Layer = 'composed',
    [string]$Holder = '',
    # How far the head may move and still be judged (the check's --head-deg, --head-mm): the fake headset is bit-for-bit still;
    # in a person's headset take -HeadDeg 1 -HeadMm 10 (research/112 section 6).
    [double]$HeadDeg = 0.25,
    [double]$HeadMm = 3.0
)
# Continue: under Stop, PowerShell 5.1 turns a native command's stderr into a terminating error; exit codes are checked instead.
$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\common.ps1"
if ($Holder) {
    $lockFile = Join-Path $MevrDataDir 'game-run.lock'
    $held = $null
    if (Test-Path -LiteralPath $lockFile) { try { $held = (Get-Content -Raw -LiteralPath $lockFile | ConvertFrom-Json).holder } catch { $held = '?' } }
    if ($held -and $held -ne $Holder) {
        Write-Output ("eyes: unusable (the game is held by '{0}', not '{1}': nothing requested)" -f $held, $Holder)
        exit 2
    }
}
$word = if ($Tag) { "eyes-$Tag" } else { 'eyes' }
if ($word.Length -gt 32) { $word = $word.Substring(0, 32) }  # the host keeps 32 characters of a tag (TestLoop's SafeTag)
if (-not $Out) {
    $Out = if ($Json) { Split-Path -Parent ([IO.Path]::GetFullPath($Json)) } else { Join-Path $MevrDataDir ("eyes\{0}-{1}" -f (Get-Date -Format 'yyyy-MM-dd_HH-mm-ss'), $word) }
}
New-Item -ItemType Directory -Force $Out | Out-Null
if (-not $Json) { $Json = Join-Path $Out 'eyes.json' }
$text = [IO.Path]::ChangeExtension($Json, '.txt')
$snapshots = Join-Path $MevrDataDir 'snapshots'
# A second of slack: the host stamps a snapshot by its own clock when it arms it, after this script's request.
$since = (Get-Date).AddSeconds(-1).ToString('yyyy-MM-ddTHH:mm:ss')
$started = Get-Date
# The wait: a snapshot writes every layer as a PNG (on ME2 at 4352x2448 an eye that is eight images, about 77 MB), so after the
# first two a burst gets one every 2.5-6 s (research/112 section 5); snapshot.ps1's own wait (3 s each) gave up at 6 of 8.
$wait = [int](20 + $Count * ($Interval + 8))
$shot = @(& (Join-Path $PSScriptRoot 'snapshot.ps1') -Count $Count -Interval $Interval -Tag $word -TimeoutSeconds $wait *>&1 | ForEach-Object { "$_" })
$took = [math]::Round(((Get-Date) - $started).TotalSeconds, 1)
# A request no game took must not wait for the next game that starts (another session's: memory stop-when-lock-refused).
$request = Join-Path $MevrDataDir 'snapshot.request'
if ((Test-Path -LiteralPath $request) -and ((Get-Content -Raw -LiteralPath $request -ErrorAction SilentlyContinue) -match "tag=$word(\s|$)")) {
    Remove-Item -LiteralPath $request -Force -ErrorAction SilentlyContinue
    $shot += 'eye-burst: the request was not taken (no game answering): removed'
}
$python = Get-Command python -ErrorAction SilentlyContinue
if (-not $python) {
    $line = 'eyes: unusable (python not found)'
    Set-Content -LiteralPath $text -Value (@($line, '--- snapshot.ps1') + $shot) -Encoding utf8
    Write-Output $line
    exit 2
}
$check = @(& python -I (Join-Path $PSScriptRoot 'eye-pair-check.py') --dir $snapshots --tag $word --since $since --layer $Layer --out $Json `
    --head-deg ([string]$HeadDeg) --head-mm ([string]$HeadMm) 2>&1 |
    ForEach-Object { "$_" })
$code = $LASTEXITCODE
$line = $check | Where-Object { $_ -like 'eyes:*' } | Select-Object -First 1
if (-not $line) { $line = "eyes: unusable (the check said nothing; exit $code)"; $code = 2 }
Set-Content -LiteralPath $text -Value (@($check) + @('', "--- snapshot.ps1 -Count $Count -Interval $Interval -Tag $word ($took s)") + $shot) -Encoding utf8
Write-Output $line
exit $code

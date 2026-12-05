# SPDX-License-Identifier: MIT
[CmdletBinding(DefaultParameterSetName = 'Live')]
param(
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE2',
    [Parameter(Mandatory)][ValidatePattern('^[A-Za-z0-9_-]{1,40}$')][string]$Scene,
    [Parameter(Mandatory)][ValidateSet('Cinema', 'InWorld')][string]$Mode,
    [ValidatePattern('^[A-Za-z0-9_-]{1,24}$')][string]$Variant = 'original',
    [ValidateSet('held', 'director')][string]$WorldLighting = 'held',
    [ValidateRange(1, 24)][int]$Count = 8,
    [ValidateRange(0.1, 10)][double]$Interval = 0.5,
    [ValidateRange(0, 30)][double]$Delay = 0,
    [ValidateRange(1, 8192)][int]$Width = 3840,
    [ValidateRange(1, 8192)][int]$Height = 3840,
    [string]$DialogueBeat = '',
    [Parameter(Mandatory, ParameterSetName = 'Live')][string]$Holder,
    [Parameter(Mandatory, ParameterSetName = 'Plan')][switch]$Plan,
    [Parameter(Mandatory, ParameterSetName = 'Archive')][string]$ArchiveFrom,
    [Parameter(Mandatory, ParameterSetName = 'Archive')][string]$ExistingTag
)
$ErrorActionPreference = 'Stop'
$tools = Split-Path $PSScriptRoot
$root = Split-Path $tools
$started = Get-Date
$lighting = if ($Mode -eq 'Cinema') { 'authored-cinema' } else { $WorldLighting }
$tag = "prt-$($Game.ToLower())-$($started.ToString('HHmmssfff'))-$([guid]::NewGuid().ToString('N').Substring(0, 6))"
$settings = [ordered]@{ game = $Game; scene = $Scene; mode = $Mode; variant = $Variant; requestedLighting = $lighting;
    dialogueBeat = $DialogueBeat; count = $Count; intervalSeconds = $Interval; delaySeconds = $Delay;
    expectedRenderExtent = @($Width, $Height); expectedSuperResolution = 'off'; expectedNeuralRendering = 'off' }

if ($Plan) {
    $settings | ConvertTo-Json -Depth 4
    return
}

. "$tools\le2-halcyon-run\session-common.ps1"
$evidence = @()
if ($ArchiveFrom) {
    $snapshots = (Resolve-Path -LiteralPath $ArchiveFrom).Path
    $captureTag = $ExistingTag
    $receipts = @(Get-ChildItem -LiteralPath $snapshots -File -Filter '*.json')
} else {
    . "$tools\common.ps1"
    $preview = $Game -eq 'LE3'
    $open = Read-RunSession $Holder $Game $false $false $false $preview
    $bin = Get-MELEBinDir $open.install $Game
    $processes = @(Get-Process MassEffect1, MassEffect2, MassEffect3 -ErrorAction SilentlyContinue)
    if ($processes.Count -ne 1) { throw 'Exactly one protected game must be running' }
    $names = Get-RunNames $Game
    Assert-RunProcess $processes[0] $open.gameProcess (Join-Path $bin "$($names.process).exe")
    $snapshots = Join-Path $MevrDataDir 'snapshots'
    if (Test-Path -LiteralPath (Join-Path $MevrDataDir 'snapshot.request')) { throw 'A snapshot request is already pending' }
    $captureTag = $tag
    # Writing and staging both 4K eyes can take longer than the requested cadence.
    $timeout = [int][Math]::Ceiling(15 + $Delay + $Count * [Math]::Max(8, $Interval + 3))
    & "$tools\snapshot.ps1" -Count $Count -Interval $Interval -Delay $Delay -Tag $captureTag -TimeoutSeconds $timeout
    if (-not $?) { Write-Warning 'The snapshot tool returned incomplete output. Archiving any usable pairs.' }
    $receipts = @(Get-ChildItem -LiteralPath $snapshots -File -Filter '*.json' | Where-Object LastWriteTime -ge $started)
    $logs = @((Get-RunRendererLog $Game), (Join-Path $bin "Logs\${Game}MEVR.log")) | Select-Object -Unique
    foreach ($log in $logs) {
        if (!(Test-Path -LiteralPath $log) -or (Get-Item -LiteralPath $log).LastWriteTime -lt $processes[0].StartTime) { continue }
        $evidence += @((Read-RunLog $log) -split '\r?\n' | Where-Object {
            $_ -match 'scene lighting:|conversation world:.*(?:Miranda|light:|director.s near plane|begins)'
        } | Select-Object -Last 100 | ForEach-Object { "[$([IO.Path]::GetFileName($log))] $_" })
    }
}

function Read-PngExtent([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    try {
        $header = New-Object byte[] 24
        if ($stream.Read($header, 0, 24) -ne 24 -or
            [BitConverter]::ToString($header, 0, 8) -ne '89-50-4E-47-0D-0A-1A-0A' -or
            [Text.Encoding]::ASCII.GetString($header, 12, 4) -ne 'IHDR') { throw "Invalid PNG header: $Path" }
        $width = [IPAddress]::NetworkToHostOrder([BitConverter]::ToInt32($header, 16))
        $height = [IPAddress]::NetworkToHostOrder([BitConverter]::ToInt32($header, 20))
        return @($width, $height)
    } finally { $stream.Dispose() }
}

$pairs = @()
$rejected = @()
foreach ($file in ($receipts | Sort-Object Name)) {
    if ($file.BaseName -notmatch '^\d{4}-\d{2}-\d{2}_\d{2}-\d{2}-\d{2}-\d{3}$') { continue }
    $record = Get-Content -LiteralPath $file.FullName -Raw | ConvertFrom-Json
    if ($record.tag -ne $captureTag -or $record.stamp -ne $file.BaseName) { continue }
    try {
        if ($Mode -eq 'Cinema') {
            if ($record.cineScreen.active -ne $true -or $record.cineScreen.kind -ne 'conversation' -or
                $record.cineScreen.stereoSource -ne $true) { throw 'Stereo conversation cinema source was not active' }
        } elseif ($record.cineScreen.active -ne $false -or $record.firstPerson.semanticMode -ne 'conversation' -or
            $record.firstPerson.rendererReportsOwned -ne $true) { throw 'An owned in-world conversation was not reported' }
        $eyes = foreach ($eye in 'left', 'right') {
            $name = "$($record.stamp)-source-$eye.png"
            $path = Join-Path $snapshots $name
            if ($name -notin $record.files -or !(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing native $eye eye" }
            $dimensions = @(Read-PngExtent $path)
            if ($dimensions[0] -ne $Width -or $dimensions[1] -ne $Height) { throw "$eye eye is $($dimensions -join 'x')" }
            [ordered]@{ eye = $eye; file = $name; sha256 = (Get-FileHash -LiteralPath $path).Hash }
        }
        $pairs += [ordered]@{ frame = $record.frame; stamp = $record.stamp; receipt = $file.Name; eyes = @($eyes) }
    } catch {
        $rejected += [ordered]@{ stamp = $record.stamp; reason = $_.Exception.Message }
    }
}

$out = Join-Path $root "scratch\portrait-captures\$($started.ToString('yyyyMMdd-HHmmssfff'))-$Game-$Scene-$Mode-$Variant"
New-Item -ItemType Directory -Path $out | Out-Null
foreach ($pair in $pairs) {
    Copy-Item -LiteralPath (Join-Path $snapshots $pair.receipt) -Destination $out
    foreach ($eye in $pair.eyes) {
        Copy-Item -LiteralPath (Join-Path $snapshots $eye.file) -Destination $out
        if ((Get-FileHash -LiteralPath (Join-Path $out $eye.file)).Hash -ne $eye.sha256) { throw 'Archived eye checksum mismatch' }
    }
}
$settings.tag = $captureTag
$settings.acceptedPairs = $pairs
$settings.rejectedPairs = $rejected
$settings.lightingLogLines = $evidence.Count
$settings.review = 'Confirm the face, spoken line, pose and lighting in the archived frames and logs.'
$settings | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $out 'run.json') -Encoding utf8
if ($evidence.Count) { $evidence | Set-Content -LiteralPath (Join-Path $out 'lighting-log.txt') -Encoding utf8 }
Write-Output "$($pairs.Count) accepted stereo pairs and $($rejected.Count) rejected in $out"
if ($pairs.Count -eq 0) { throw 'No usable stereo conversation source pairs were found' }

# SPDX-License-Identifier: MIT
# What a game's logs said since your last look: the new lines of the mod's log (and Halcyon's, with -Halcyon), optionally
# only those with a tag, from where this cursor last stopped. The first call with a cursor shows the last -Last lines.
#
#   powershell -NoProfile -File tools\mevr-log.ps1 -Game LE2                      # new lines since my last call
#   powershell -NoProfile -File tools\mevr-log.ps1 -Game LE1 -Tag 'convo:|holsters:'
#   powershell -NoProfile -File tools\mevr-log.ps1 -Game LE3 -Errors              # faults, refusals, stand-downs only
#   powershell -NoProfile -File tools\mevr-log.ps1 -Game LE2 -Halcyon -Last 80
#   powershell -NoProfile -File tools\mevr-log.ps1 -Game LE1 -Cursor lane-b       # a cursor of your own (default: one per log)
#
# Why (research/93): 3,918 agent calls in seven weeks were "what was logged since my last command", by hand (tail -N,
# Select-String -Last N), and 55% of console.ps1 calls were followed by a read of the mod's log. A log that started again
# (a new launch: smaller than the cursor, or a new creation time) is read from its start. Always exits 0.
param(
    [ValidateSet('LE1', 'LE2', 'LE3', 'auto')][string]$Game = 'auto',
    [string]$Tag = '',
    [switch]$Errors,
    [switch]$Halcyon,
    [int]$Last = 40,
    [string]$Cursor = 'default',
    [int]$Max = 400
)

$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\common.ps1"
if ($Game -eq 'auto') {
    $p = @(Get-Process MassEffect1, MassEffect2, MassEffect3 -ErrorAction SilentlyContinue) | Sort-Object StartTime -Descending | Select-Object -First 1
    $Game = if ($p) { 'LE' + $p.ProcessName.Substring(10) } else { 'LE1' }
}
$root = (Find-MELEInstall).Root
$bin = Get-MELEBinDir $root $Game
$path = if ($Halcyon) {
    @((Join-Path $env:LOCALAPPDATA 'MELEVR\MELEVR_Log.txt'), (Join-Path $env:LOCALAPPDATA 'MELE2VR\MELE2VR_Log.txt'),
      (Join-Path $env:LOCALAPPDATA 'MELE3VR\MELE3VR_Log.txt'), (Join-Path $bin 'MELE3VR_Log.txt'))[[int]$Game.Substring(2) - 1]
} else { Join-Path $bin "Logs\${Game}MEVR.log" }
if (-not (Test-Path -LiteralPath $path)) { Write-Output "mevr-log: no log at $path"; exit 0 }

$cursorDir = Join-Path $MevrDataDir 'log-cursors'
New-Item -ItemType Directory -Force $cursorDir | Out-Null
$cursorFile = Join-Path $cursorDir ("$Game-$(if ($Halcyon) { 'halcyon' } else { 'mod' })-$($Cursor -replace '[^\w.-]', '_').txt")
$item = Get-Item -LiteralPath $path
$created = $item.CreationTimeUtc.Ticks
$offset = -1
if (Test-Path -LiteralPath $cursorFile) {
    $c = (Get-Content -Raw -LiteralPath $cursorFile).Trim() -split ' '
    if ($c.Count -ge 2 -and [long]$c[1] -eq $created -and [long]$c[0] -le $item.Length) { $offset = [long]$c[0] }
    else { $offset = 0 }   # the log started again: read it from its start
}

# Read from the offset (or the tail), sharing the file with the game that writes it.
$fs = [IO.File]::Open($path, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
try {
    $length = $fs.Length
    $from = $offset
    $first = $false
    # A new cursor reads the tail: 256 KB, or 8 MB when filtering (the lines asked for may be far back).
    if ($offset -lt 0) { $first = $true; $from = [Math]::Max(0, $length - $(if ($Tag -or $Errors) { 8MB } else { 256KB })) }
    $fs.Seek($from, [IO.SeekOrigin]::Begin) | Out-Null
    $buf = New-Object byte[] ($length - $from)
    $read = 0
    while ($read -lt $buf.Length) { $n = $fs.Read($buf, $read, $buf.Length - $read); if ($n -le 0) { break }; $read += $n }
} finally { $fs.Dispose() }
$text = [Text.Encoding]::UTF8.GetString($buf, 0, $read)
# Only whole lines: a line the game is still writing waits for the next call.
$end = $text.LastIndexOf("`n")
$consumed = if ($end -ge 0) { [Text.Encoding]::UTF8.GetByteCount($text.Substring(0, $end + 1)) } else { 0 }
$lines = if ($end -ge 0) { $text.Substring(0, $end).Split("`n") | ForEach-Object { $_.TrimEnd("`r") } } else { @() }
$total = @($lines).Count
if ($Tag) { $lines = @($lines | Where-Object { $_ -match $Tag }) }
# The mod's [warn]/[error] lines, Halcyon's ERROR/WARN, and the stand-downs and faults the mod logs at info.
if ($Errors) { $lines = @($lines | Where-Object { $_ -match '\] \[(warn|warning|error|critical)\]|\| (ERROR|WARN)|(?i)\bstood down\b|\bstands down\b|access violation|\bexception\b|\bcrash' }) }
if ($first) { $lines = @($lines | Select-Object -Last $Last) }
$shown = @($lines)
if ($shown.Count -gt $Max) { $shown = @($shown | Select-Object -Last $Max) }
"[$(if ($first) { "mevr-log: $Game $(Split-Path $path -Leaf), the last lines (a new cursor '$Cursor')" } else { "mevr-log: $Game $(Split-Path $path -Leaf), $total new lines since cursor '$Cursor'" })$(if ($Tag -or $Errors) { ", $(@($lines).Count) matching" })$(if ($shown.Count -lt @($lines).Count) { ", the last $Max shown" })]"
$shown
[IO.File]::WriteAllText($cursorFile, "$($from + $consumed) $created")
exit 0

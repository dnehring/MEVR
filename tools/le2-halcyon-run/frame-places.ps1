# SPDX-License-Identifier: MIT
# ME3's frame time at a list of places, at the settings as they are: with an ME3 renderer-preview stretch open (prep.ps1 -FakeDriver
# mevrfake -HeadsetProfile psvr2, best with -FakeGpuLoadMs 5: the skill perf-measurement), each place is loaded, the 10 s head turn
# looped, and -Rounds captures of -Seconds taken (tools/perf-probe.ps1). One line a place: the render thread's work (median, p90), the
# frame interval, the draws, the GPU spans, and how many compilers ran meanwhile.
#
#   tools\le2-halcyon-run\frame-places.ps1 -Holder <you> [-Places cic,BioP_KroGar:14,...] [-Rounds 2] [-Seconds 10] [-Tag a]
#       [-Combos 'umbraQueryWait=1;ue3QueryWait=1','umbraQueryWait=0;ue3QueryWait=0']   # [Performance] settings compared at each
#       place, alternating within a round (tools/perf-matrix.ps1, whose table is printed)
#
# A place is a mission save (<map>:<number>, tools/mission-saves.py) or `cic` (Save_0031 of the career that has one: the Normandy).
param(
    [Parameter(Mandatory)][string]$Holder,
    [string[]]$Places = @('cic', 'BioP_KroGar:14', 'BioP_KroGar:16'),
    [int]$Rounds = 2,
    [int]$Seconds = 10,
    [int]$SettleS = 12,   # a fight's spawns and the streaming, before the first round
    [string[]]$Combos = @(),
    [string]$Tag = 'a'
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
. (Join-Path $W 'tools\common.ps1')
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le3-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME3 stretch is open' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME3 stretch is held by '$($open.holder)', not '$Holder'" }
$out = Join-Path $open.session ("frame-places-$Tag-" + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null
$turn = Join-Path $MevrDataDir 'recordings\look-10s.mevrrec'
if (-not (Test-Path -LiteralPath $turn)) { & python (Join-Path $W 'tools\make-look-recording.py') $turn 10 | Out-Null }

function Number([string[]]$text, [string]$pattern, [int]$column) {
    foreach ($l in $text) {
        if ($l -match $pattern) {
            $n = @([regex]::Matches($l.Substring($matches[0].Length), '-?\d+\.\d+') | ForEach-Object { [double]$_.Value })
            if ($n.Count -gt $column) { return $n[$column] }
        }
    }
    return $null
}

$rows = @()
foreach ($p in $Places) {
    $name = $p -replace ':', '-'
    try {
        if ($p -eq 'cic') {
            $saves = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'BioWare\Mass Effect Legendary Edition\Save\ME3'
            $career = @(Get-ChildItem -LiteralPath $saves -Directory | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'Save_0031.pcsav') } | Select-Object -First 1).Name
            & (Join-Path $PSScriptRoot 'load.ps1') -Holder $Holder -Game LE3 -RendererPreview -Save "$career\Save_0031.pcsav" | Out-Null
        } else {
            $map, $n = $p -split ':'
            & (Join-Path $PSScriptRoot 'mission-saves.ps1') -Holder $Holder -Map $map -Only ([int]$n) -NoSnapshot | Out-File (Join-Path $out "$name-load.txt")
        }
        & (Join-Path $W 'tools\console.ps1') 'mevr god on' 'mevr state' | Out-File (Join-Path $out "$name-state.txt")
        if ($Combos.Count) {
            Start-Sleep -Seconds $SettleS
            Write-Host "== $p"
            & (Join-Path $W 'tools\perf-matrix.ps1') -Game LE3 -Combos $Combos -Rounds $Rounds -Seconds $Seconds -Settle 4 -Snapshots 0 -Recording $turn `
                -Tag "$Tag-$name" -OutDir (Join-Path $out "matrix-$name") *>&1 | ForEach-Object { "$_" } | Tee-Object (Join-Path $out "$name-matrix.txt") |
                Select-Object -Last (6 + 2 * $Combos.Count) | ForEach-Object { Write-Host $_ }
            continue
        }
        & (Join-Path $W 'tools\replay.ps1') -Path $turn -Loop | Out-Null
        Start-Sleep -Seconds $SettleS
        for ($r = 1; $r -le $Rounds; $r++) {
            $busy = @(Get-Process cl, link, MSBuild, ctest -ErrorAction SilentlyContinue).Count
            $text = @(& (Join-Path $W 'tools\perf-probe.ps1') -Seconds $Seconds -Tag "$Tag-$name-r$r" *>&1 | ForEach-Object { "$_" })
            $text | Out-File (Join-Path $out "$name-r$r.txt")
            $csv = Get-ChildItem (Join-Path $MevrDataDir 'perf') -Filter "*$Tag-$name-r$r-frames.csv" | Sort-Object LastWriteTime | Select-Object -Last 1
            $rows += [pscustomobject]@{
                place = $p; round = $r
                workMs = Number $text '^\s*busy, without the XR waits' 0; workP90 = Number $text '^\s*busy, without the XR waits' 1
                intervalMs = Number $text '^\s*frame interval' 0; intervalP90 = Number $text '^\s*frame interval' 1
                draws = Number $text '^\s*whole frame' 0; drawsP90 = Number $text '^\s*whole frame' 1
                gpuLeft = Number $text '^\s*span: left eye' 0; gpuRight = Number $text '^\s*span: right eye' 0
                compilers = $busy; frames = if ($csv) { $csv.FullName } else { '' }
            }
        }
    } catch { Write-Host "$p`: $($_.Exception.Message)" }
    finally { & (Join-Path $W 'tools\replay.ps1') -Stop | Out-Null }
}
if ($Combos.Count) { Write-Host $out; return }
$rows | ConvertTo-Json -Depth 3 | Out-File (Join-Path $out 'places.json')
$rows | Select-Object place, round, workMs, workP90, intervalMs, intervalP90, draws, drawsP90, gpuLeft, gpuRight, compilers | Format-Table -AutoSize | Out-String -Width 200 | Write-Host
Write-Host $out

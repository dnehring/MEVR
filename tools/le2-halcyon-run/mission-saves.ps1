# SPDX-License-Identifier: MIT
# Loads the mission saves tools/mission-saves.py wrote, one after another, and records how each came up (research/135): with an
# ME3 renderer-preview stretch open (prep.ps1, launch.ps1), each save is copied into the runner's slot 990 of a career, loaded
# by load.ps1, given -SettleS seconds in the drawn world, and asked for the state, the streamed levels and what stands around
# Shepard, with an eye snapshot. tools/mission-saves.py judge turns the answers into a verdict (ok, or what is wrong: another
# world, not a mission's pawn, far from its place, its level not shown) and adds it to the mission's results.jsonl, which
# `mission-saves.py dictionary` shows. The game is left standing in the last save (to test the Atlas or a gun there); the slot
# goes back with the stretch's restore.
#
#   tools\le2-halcyon-run\mission-saves.ps1 -Holder <you> -Map BioP_Cat004 [-Only 3,14] [-SettleS 6] [-NoSnapshot]
param(
    [Parameter(Mandatory)][string]$Holder,
    [Parameter(Mandatory)][string]$Map,
    [int[]]$Only = @(),
    [string]$Career = '',          # the career folder that lends its slot 990; default: the first one with a Save_0031
    [ValidateRange(1, 60)][double]$SettleS = 6,
    [ValidateRange(30, 300)][int]$LoadTimeoutS = 120,
    [switch]$NoGod,
    [switch]$NoSnapshot,
    [switch]$StopOnFailure
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$current = Join-Path $env:LOCALAPPDATA 'MEVR\sessions\le3-current.json'
if (-not (Test-Path -LiteralPath $current)) { throw 'no ME3 stretch is open: prep.ps1 and launch.ps1 first' }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open ME3 stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process MassEffect3 -ErrorAction SilentlyContinue)) { throw 'ME3 is not running' }
$folder = Join-Path $env:LOCALAPPDATA "MEVR\scene-data\le3\missions\saves\$($Map.ToLowerInvariant())"
$manifest = Get-Content -LiteralPath (Join-Path $folder 'manifest.json') -Raw -Encoding UTF8 | ConvertFrom-Json
$rows = @($manifest.saves | Where-Object { $Only.Count -eq 0 -or $Only -contains $_.number })
if ($rows.Count -eq 0) { throw "no such save of $Map (python tools/mission-saves.py list $Map)" }
$saves = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'BioWare\Mass Effect Legendary Edition\Save\ME3'
if (-not $Career) {
    $Career = @(Get-ChildItem -LiteralPath $saves -Directory | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'Save_0031.pcsav') } | Select-Object -First 1).Name
}
if (-not $Career -or -not (Test-Path -LiteralPath (Join-Path $saves $Career))) { throw 'no career folder to lend its slot 990: give -Career' }
$slot = Join-Path (Join-Path $saves $Career) 'Save_0990.pcsav'   # the runner's own (990-999), never a player's
$out = Join-Path $open.session ("mission-saves-$($Map.ToLowerInvariant())-" + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null

function Ask([string]$command) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds 10 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value ((Get-Date -Format 'HH:mm:ss.fff') + " > $command`n$joined`n")
    return $joined
}

$bad = 0
$done = 0
foreach ($row in $rows) {
    $began = Get-Date
    $evidence = [ordered]@{ map = $manifest.map; number = $row.number; sha256 = $row.sha256; at = $began.ToString('s'); loadError = $null
        state = ''; chunks = ''; around = ''; snapshot = ''; seconds = 0 }
    Copy-Item -LiteralPath (Join-Path $folder $row.file) -Destination $slot -Force
    try {
        & "$PSScriptRoot\load.ps1" -Holder $Holder -Game LE3 -RendererPreview -Save $slot -AutosaveAtLoad -TimeoutSeconds $LoadTimeoutS | Out-Null
        & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\game-watch.ps1') -UntilWorld -TimeoutS 60 -Quiet | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "the world was not drawn (game-watch exit $LASTEXITCODE)" }
    } catch { $evidence.loadError = $_.Exception.Message }
    if (Get-Process MassEffect3 -ErrorAction SilentlyContinue) {
        if (-not $NoGod -and -not $evidence.loadError) { Ask 'god' | Out-Null }  # ME3's own switch, off after each load (`mevr god` is ME2's)
        Start-Sleep -Seconds $SettleS
        $evidence.state = Ask 'mevr state'
        $evidence.chunks = Ask 'mevr stream chunks'
        $evidence.around = Ask 'mevr context'
        if (-not $NoSnapshot) {
            $shot = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\snapshot.ps1') -Tag "$($Map.ToLowerInvariant())-$($row.number)" 2>$null
            $evidence.snapshot = "$(@($shot) | Where-Object { $_ -match 'left\.png' } | Select-Object -First 1)"
        }
    } else { $evidence.loadError = "the game is gone. $($evidence.loadError)" }
    $evidence.seconds = [Math]::Round(((Get-Date) - $began).TotalSeconds, 1)
    $file = Join-Path $out "$($row.number).json"
    [IO.File]::WriteAllText($file, ($evidence | ConvertTo-Json -Depth 5))
    $done++
    & python -I (Join-Path $W 'tools\mission-saves.py') judge $file
    if ($LASTEXITCODE -ne 0) { $bad++; if ($StopOnFailure) { break } }
    if (-not (Get-Process MassEffect3 -ErrorAction SilentlyContinue)) { Write-Output 'mission-saves: ME3 is gone, stopping here'; break }
}
Write-Output "mission-saves: $done of $($rows.Count) saves loaded, $bad not ok; $out"

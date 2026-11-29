# SPDX-License-Identifier: MIT
# The sequels' regression set of first-person scenes, played and judged (research/96-me2-first-person-audit.md; ME1's twin is
# tools/conversation-audit.ps1, the skill `first-person-scene-audit`): every scene of tools/sequel-conversation-audit-set.json from
# its save or fixture, with the overhead records on, through the sequels' runner (tools/le2-halcyon-run: prep, launch, load, the
# scene by conversation-world.ps1, finish), then the rules' findings (tools/scene_audit.py through tools/conversation-stance.py)
# compared with tools/sequel-conversation-audit-baseline.json. About 2 minutes a scene.
#
#   tools\sequel-conversation-audit.ps1 -Holder <you> [-Only LE2:normw_starter_h,...] [-NoPrep] [-BuildDir <tree>]
#   tools\sequel-conversation-audit.ps1 -Holder <you> -Canaries [-Canary person-vanished]   the broken runs: each must be caught
#   tools\sequel-conversation-audit.ps1 -Holder <you> -WriteBaseline     the run's numbers become the baseline (a change judged good)
#   tools\sequel-conversation-audit.ps1 -Judge <yyyy-MM-ddTHH:mm:ss> [-WriteBaseline]   judge records already written, no game
#   tools\sequel-conversation-audit.ps1 -Plan                            what it would play, no game
#
# -NoPrep plays in the stretch the holder already has open (prep.ps1 and launch.ps1 done; nothing restored at the end); without it
# the script opens a stretch (prep.ps1 -BuildDir, launch.ps1) and closes it (finish.ps1) whatever happened. Take the run lock first
# (tools\le2-halcyon-run\run-lock.ps1 -Take -Wait -Holder <you>). Exit code 1 on a regression or a broken run that passed clean.
param(
    [string]$Holder = '',
    [string]$Set = '',
    [string]$Baseline = '',
    [string[]]$Only = @(),
    [switch]$NoPrep,
    [string]$BuildDir = '',
    [switch]$WriteBaseline,
    [string]$Judge = '',
    [switch]$Plan,
    [switch]$Canaries,
    [string[]]$Canary = @()
)
# Continue: under Stop, PowerShell 5.1 turns a native command's stderr into a terminating error (a load whose receipt failed only
# because the level's own autosave changed the save descriptor stopped a whole run, 2026-11-28); exit codes are checked instead.
$ErrorActionPreference = 'Continue'
$tools = $PSScriptRoot
$top = Split-Path $tools -Parent
$runner = Join-Path $tools 'le2-halcyon-run'
$Only = @($Only | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$Canary = @($Canary | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if (-not $Set) { $Set = Join-Path $tools 'sequel-conversation-audit-set.json' }
if (-not $Baseline) { $Baseline = Join-Path $tools 'sequel-conversation-audit-baseline.json' }
if (-not $BuildDir) { $BuildDir = Join-Path $top 'build-trilogy' }
$stance = Join-Path $tools 'conversation-stance.py'
$data = Get-Content -Raw $Set | ConvertFrom-Json
$game = if ($data.game) { $data.game } else { 'LE2' }
$saves = Join-Path ([Environment]::GetFolderPath('MyDocuments')) ("BioWare\Mass Effect Legendary Edition\Save\{0}" -f $(if ($game -eq 'LE3') { 'ME3' } else { 'ME2' }))
# The runner's mode switches on every prep, launch, load and finish (the skill `sequel-run`: ME3 is -RendererPreview).
$mode = @('-Holder', $Holder, '-Game', $game)
if ($game -eq 'LE3') { $mode += '-RendererPreview' }

function Expand([string]$path) { [Environment]::ExpandEnvironmentVariables($path) }

function Judge-Run([string]$since) {
    Write-Host "##### findings since $since"
    & python -I $stance --findings --since $since | ForEach-Object { Write-Host $_ }
    if ($WriteBaseline) {
        & python -I $stance --baseline-write $Baseline --since $since | ForEach-Object { Write-Host $_ }
        return 0
    }
    if (-not (Test-Path $Baseline)) {
        Write-Host "no baseline at $Baseline yet: run again with -WriteBaseline once this run is judged good"
        return 0
    }
    Write-Host "##### against the baseline ($Baseline)"
    & python -I $stance --baseline-compare $Baseline --since $since | ForEach-Object { Write-Host $_ }
    return $LASTEXITCODE
}

if ($Judge) { exit (Judge-Run $Judge) }

# The save a scene loads: its own (a career's file, loaded only), or its fixture written into the run's slot.
function Scene-Save($s) {
    if ($s.save) { return $s.save }
    $f = $s.fixture
    if (-not $f -or $f.slot -lt 990 -or $f.slot -gt 999) { throw "$($s.key): a fixture needs a slot 990-999 (the run's own)" }
    $name = 'Save_0{0}.pcsav' -f $f.slot
    $target = Join-Path (Join-Path $saves $f.career) $name
    if ($Plan) { return (Join-Path $f.career $name) }
    if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target }  # an earlier scene's (the run's own slot)
    if ($null -ne $f.state) {
        $made = & python -I (Join-Path $runner 'lazarus-fixture.py') (Expand $f.from) $target --state $f.state 2>&1
        Write-Host ("fixture: " + ($made -join ' '))
        if ($LASTEXITCODE -ne 0) { throw "$($s.key): the fixture was not written" }
    } else {
        Copy-Item -LiteralPath (Expand $f.from) -Destination $target
        Write-Host "fixture: $(Expand $f.from) -> $target"
    }
    return (Join-Path $f.career $name)
}

# One scene: load, settle, play it in first person with the records on.
function Play-Scene($s, [string[]]$extraBefore, [string[]]$finally) {
    $save = Scene-Save $s
    $hands = if ($s.hands) { $s.hands } elseif ($data.hands) { $data.hands } else { 'view' }
    $cw = @{ Holder = $Holder; Game = $game; Start = $s.start; Stances = $true; Hands = $hands; Tag = (($s.key -split ':')[-1] -replace '[^A-Za-z0-9_-]', '-') }
    if ($s.seconds) { $cw.Seconds = [double]$s.seconds }
    if ($null -ne $s.faceYaw) { $cw.FaceYaw = [double]$s.faceYaw }
    if ($null -ne $s.pitch) { $cw.Pitch = [double]$s.pitch }
    if ($s.replies) { $cw.Replies = $true }
    if ($s.pick) { $cw.Pick = [int]$s.pick }
    if ($s.walk) { $cw.Walk = [double]$s.walk }
    $before = @($s.before) + @($extraBefore) | Where-Object { $_ }
    if ($before.Count -gt 0) { $cw.Before = [string[]]$before }
    if ($finally.Count -gt 0) { $cw.Finally = [string[]]$finally }
    if ($Plan) { Write-Host ("{0}: load {1}; conversation-world.ps1 {2}" -f $s.key, $save, (($cw.GetEnumerator() | ForEach-Object { "-$($_.Key) $($_.Value -join ',')" }) -join ' ')); return }
    Write-Host "##### $($s.key): $($s.kind)"
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'load.ps1') @mode -Save $save 2>&1 | Select-Object -Last 2 | ForEach-Object { Write-Host $_ }
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $tools 'game-watch.ps1') -UntilWorld -TimeoutS 120 2>&1 | Select-Object -Last 1 | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) { throw "$($s.key): the world was not drawn after the load (game-watch exit $LASTEXITCODE)" }
    if ($s.settleS) { Start-Sleep -Seconds ([int]$s.settleS) }
    & (Join-Path $runner 'conversation-world.ps1') @cw 2>&1 | Select-Object -Last 3 | ForEach-Object { Write-Host $_ }
}

$code = 0
$began = Get-Date -Format 'yyyy-MM-ddTHH:mm:ss'
$opened = $false
try {
    if (-not $Plan) {
        if (-not $Holder) { throw '-Holder is required to play (the run lock''s holder)' }
        if (-not $NoPrep) {
            & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'prep.ps1') @mode -Tag 'sequel-audit' -BuildDir $BuildDir 2>&1 | Select-Object -Last 3 | ForEach-Object { Write-Host $_ }
            if ($LASTEXITCODE -ne 0) { throw 'prep failed' }
            $opened = $true
            & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'launch.ps1') @mode 2>&1 | Select-Object -Last 3 | ForEach-Object { Write-Host $_ }
            if ($LASTEXITCODE -ne 0) { throw 'launch failed' }
        }
    }
    if ($Canaries) {
        foreach ($c in $data.canaries) {
            if ($Canary.Count -gt 0 -and $Canary -notcontains $c.name) { continue }
            $s = $data.scenes | Where-Object { $_.key -eq $c.key } | Select-Object -First 1
            if (-not $s) { Write-Host "broken run $($c.name): no scene $($c.key) in the set"; $code = 1; continue }
            $from = Get-Date -Format 'yyyy-MM-ddTHH:mm:ss'
            Play-Scene $s @($c.switch) @($c.restore)
            if ($Plan) { continue }
            $found = @(& python -I $stance --findings --since $from 2>&1)
            $hit = @($c.mustFind | Where-Object { $rule = $_; $found | Where-Object { $_ -match ("\] {0}:" -f [regex]::Escape($rule)) } })
            if ($hit.Count -gt 0) {
                Write-Host "broken run $($c.name): caught by $($hit -join ', ')"
            } else {
                Write-Host "BLIND: broken run $($c.name) ($($c.breaks)) passed: none of $($c.mustFind -join ', ') found"
                $code = 1
            }
        }
    } else {
        foreach ($s in $data.scenes) {
            if ($Only.Count -gt 0 -and $Only -notcontains $s.key) { continue }
            try { Play-Scene $s @() @() } catch { Write-Host "scene $($s.key) not played: $($_.Exception.Message)"; $code = 1 }
        }
    }
} finally {
    if ($opened) {
        & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $runner 'finish.ps1') @mode 2>&1 | Select-Object -Last 4 | ForEach-Object { Write-Host $_ }
    }
}
if ($Plan -or $Canaries) { exit $code }
exit ([math]::Max($code, (Judge-Run $began)))

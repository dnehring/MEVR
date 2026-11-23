# SPDX-License-Identifier: MIT
# The QA combinations' runner (research/88, docs/trilogy-plan.md T61): steps through combination specs (tools/qa-combos/specs/*.json,
# or a matrix of them) in the running game, unattended, and writes what each could and couldn't set up and whether it cast.
# Per spec of this game:
#   1. ME2/ME3: the save. combo.py writes a new save from the spec's base (the class, its powers and ranks, the mapped powers,
#      the loadout, the place) into the base's career folder as Save_09NN.pcsav, and load.ps1 loads it (the engine's own load).
#      ME1: the level by `open` (UNC20 through tools/mako-start.ps1 and the Mako's exit); the class is the career's.
#   2. The console: combo.py's lines (ME1's bonus talents; the sequels' `mevr qa power`, which confirms or adds each power and
#      sets its rank), then the spec's own lines (god mode, hostiles).
#   3. The equip: the power wheel opened, its tile picked and equipped from the console (`mevr powerwheel open|pick|equip`).
#   4. The check: `mevr qa status` against the spec (combo.py check), a snapshot.
#   5. probe "cast": ME2/ME3 through tools/le2-halcyon-run/powers.ps1 -Only push -OnlyPower <it> (a replayed left hand locks the
#      nearest hostile and pushes; -Drone on Freedom's Progress, whose drone factory makes the hostile); ME1 by the console's
#      head-aimed lock and push (`mevr powerwheel aimhead on`, `push`), the wheel's casts counted before and after.
# Results: <out>\<spec id>\ (save receipt, console.txt, status.json, check.json, cast.txt) and <out>\summary.txt.
#
#   ME2: tools\le2-halcyon-run\prep.ps1 -Holder <you>; launch.ps1 -Holder <you>; then
#        tools\qa-combos\run.ps1 -Holder <you> -Spec tools\qa-combos\specs\le2-vanguard-charge.json
#        (restore.ps1 -Holder <you> at the end of the task: it moves the Save_09NN files aside with everything else the runs made)
#   ME3: the same with -Game LE3 -RendererPreview on prep, launch and here.
#   ME1: tools\le2-halcyon-run\run-lock.ps1 -Take -Holder <you>; tools\fake-headset-session.ps1 -Tag qa -Command
#        "tools\qa-combos\run.ps1 -Game LE1 -Spec tools\qa-combos\specs\le1-soldier-throw.json"; run-lock.ps1 -Release ...
#   -Matrix tools\qa-combos\matrices\power-vfx.json runs every spec of -Game in it, in order; -KeepGoing past a failed one.
param(
    [string]$Holder = '',
    [string[]]$Spec = @(),
    [string]$Matrix = '',
    [ValidateSet('LE1', 'LE2', 'LE3')][string]$Game = 'LE2',
    [switch]$RendererPreview,
    [switch]$NoCast,
    [switch]$KeepGoing,
    [string]$Out = ''
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$combo = Join-Path $PSScriptRoot 'combo.py'
$run = Join-Path $W 'tools\le2-halcyon-run'
$saveRoot = Join-Path ([Environment]::GetFolderPath('MyDocuments')) "BioWare\Mass Effect Legendary Edition\Save\ME$($Game.Substring(2))"

if ($Game -ne 'LE1') {
    if (-not $Holder) { throw "-Holder: the open $Game stretch's holder (prep.ps1, launch.ps1)" }
    $current = Join-Path $env:LOCALAPPDATA ("MEVR\sessions\{0}-current.json" -f $Game.ToLowerInvariant())
    if (-not (Test-Path -LiteralPath $current)) { throw "no $Game stretch is open: prep.ps1 and launch.ps1 first" }
    $open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
    if ($open.holder -ne $Holder) { throw "the open $Game stretch is held by '$($open.holder)', not '$Holder'" }
    if ($Game -eq 'LE3' -and [bool]$open.rendererPreview -ne [bool]$RendererPreview) { throw 'pass -RendererPreview as the ME3 stretch was prepared' }
    if (-not $Out) { $Out = Join-Path $open.session ('qa-combos-' + (Get-Date -Format 'HHmmss')) }
} elseif (-not $Out) {
    $Out = Join-Path $env:LOCALAPPDATA ('MEVR\qa-combos\' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
}
if (-not (Get-Process ("MassEffect" + $Game.Substring(2)) -ErrorAction SilentlyContinue)) { throw "ME$($Game.Substring(2)) is not running" }
New-Item -ItemType Directory -Force $Out | Out-Null

$specs = @($Spec | ForEach-Object { (Resolve-Path -LiteralPath $_).Path })
if ($Matrix) { $specs += @(& python -I $combo matrix $Matrix); if ($LASTEXITCODE) { throw "the matrix $Matrix doesn't validate" } }
if ($specs.Count -eq 0) { throw '-Spec <file>... or -Matrix <file>' }

$script:dir = $Out
function Ask([string]$command, [int]$timeout = 15) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds $timeout 2>$null
    $joined = (($text | Where-Object { $_ }) -join "`n")
    Add-Content -LiteralPath (Join-Path $script:dir 'console.txt') -Value "> $command`n$joined`n"
    return $joined
}
function JsonLine([string]$text) {
    $line = $text -split "`n" | Where-Object { $_ -match '^\s*\{' } | Select-Object -First 1
    if ($line) { return $line } else { return $null }
}
function Wheel { $j = JsonLine (Ask 'mevr powerwheel status'); if ($j) { $j | ConvertFrom-Json } else { $null } }
function Mode {
    $s = Ask 'mevr vehicle'
    if ($s -match 'map (\S+), game mode (-?\d+),') { return @{ map = $Matches[1]; mode = [int]$Matches[2] } }
    return $null
}
function WaitMode([int]$mode, [int]$seconds) {
    $until = (Get-Date).AddSeconds($seconds)
    while ((Get-Date) -lt $until) { $m = Mode; if ($m -and $m.mode -eq $mode) { return $m }; Start-Sleep -Seconds 2 }
    return $null
}
function Norm([string]$name) { return ($name -replace '[^A-Za-z0-9]', '').ToLowerInvariant() }
# A child script with its output and exit code (Windows PowerShell 5.1 makes a native's stderr an error under Stop).
function Child([string]$file, [string[]]$arguments) {
    $old = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $text = @(& powershell -NoProfile -ExecutionPolicy Bypass -File $file @arguments 2>&1 | ForEach-Object { "$_" })
        $code = $LASTEXITCODE
    } finally { $ErrorActionPreference = $old }
    return [pscustomobject]@{ text = $text; code = $code }
}

# The equip through the power wheel from the console: opened (its roster is read while open), the tile picked, X let go.
function Equip([string]$power) {
    Ask 'mevr powerwheel open' | Out-Null
    Start-Sleep -Milliseconds 1200
    $state = Wheel
    $roster = @($state.roster)
    $want = Norm $power
    $index = -1
    for ($i = 0; $i -lt $roster.Count; ++$i) {
        $n = Norm $roster[$i]
        if ($n -eq $want -or $n.Contains($want) -or $want.Contains($n)) { $index = $i; break }
    }
    if ($index -lt 0) {
        Ask 'mevr powerwheel close' | Out-Null
        return "not on the wheel (roster: $($roster -join ', '))"
    }
    Ask "mevr powerwheel pick $index" | Out-Null
    Start-Sleep -Milliseconds 600
    Ask 'mevr powerwheel equip' | Out-Null
    Start-Sleep -Milliseconds 1200
    $after = Wheel
    return "tile $index ($($roster[$index])) of $($roster.Count): equipped '$($after.equipped)', mapped '$($after.mappedPower)', last '$($after.last)'"
}

$summary = New-Object System.Collections.Generic.List[string]
foreach ($path in $specs) {
    $data = Get-Content -LiteralPath $path -Raw | ConvertFrom-Json
    if ($data.game -ne $Game) { $summary.Add("SKIP $($data.id): $($data.game) (this run is $Game's)"); continue }
    $script:dir = Join-Path $Out $data.id
    New-Item -ItemType Directory -Force $script:dir | Out-Null
    $verdict = 'FAIL'
    $note = ''
    try {
        & python -I $combo validate $path | Out-Null
        if ($LASTEXITCODE) { throw "the spec doesn't validate" }
        Write-Output "== $($data.id)"
        if ($Game -ne 'LE1') {
            # 1. The save, into the base's career folder (new file), and the engine's own load of it.
            $base = [Environment]::ExpandEnvironmentVariables([string]$data.base.save) -replace '/', '\'
            if (-not $base) { throw 'a sequel spec needs base.save' }
            if (-not [IO.Path]::IsPathRooted($base)) { $base = Join-Path $saveRoot $base }
            if (-not (Test-Path -LiteralPath $base)) { throw "no base save $base" }
            $career = if ($data.base.career) { [string]$data.base.career } else { Split-Path -Leaf (Split-Path -Parent $base) }
            $folder = Join-Path $saveRoot $career
            if (-not (Test-Path -LiteralPath $folder)) { throw "no career folder $folder" }
            $name = ''
            for ($n = 901; $n -le 999; ++$n) { $c = 'Save_{0:D4}.pcsav' -f $n; if (-not (Test-Path -LiteralPath (Join-Path $folder $c))) { $name = $c; break } }
            if (-not $name) { throw "no free Save_09NN in $folder" }
            $target = Join-Path $folder $name
            $receipt = & python -I $combo save $path --base $base --out $target --receipt (Join-Path $script:dir 'save-receipt.json')
            if ($LASTEXITCODE) { throw "combo.py save failed: $receipt" }
            $r = ($receipt -join "`n") | ConvertFrom-Json
            Write-Output ("save: {0} change(s) into {1}\{2}; can't: {3}" -f @($r.changes).Count, $career, $name, ($(if (@($r.refused).Count) { $r.refused -join ' | ' } else { 'nothing' })))
            $loadArgs = @('-Holder', $Holder, '-Game', $Game, '-Save', "$career\$name")
            if ($RendererPreview) { $loadArgs += '-RendererPreview' }
            $loaded = Child (Join-Path $run 'load.ps1') $loadArgs
            $loaded.text | Set-Content -LiteralPath (Join-Path $script:dir 'load.txt') -Encoding utf8
            if ($loaded.code) { throw "load.ps1 refused or failed: $(($loaded.text | Select-Object -Last 3) -join ' | ')" }
            Write-Output "loaded: $(($loaded.text | Select-Object -Last 1))"
            Start-Sleep -Seconds 4
        } elseif ($data.level -and $data.level.map) {
            # ME1: the level by `open` (UNC20: the Mako's landing, then on foot, as tools/power-arena.ps1).
            $m = Mode
            if (-not $m -or $m.map -ne $data.level.map) {
                if ($data.level.map -eq 'BIOA_UNC20') { & (Join-Path $W 'tools\mako-start.ps1') *> (Join-Path $script:dir 'open.txt') }
                else { Ask "open $($data.level.map)" | Out-Null; Start-Sleep -Seconds 10 }
                $m = Mode
            }
            if ($m -and $m.mode -eq 1) { Ask 'mevr vehicle exit' | Out-Null; $m = WaitMode 0 30 }
            if (-not $m -or $m.map -ne $data.level.map -or $m.mode -ne 0) { throw "not on foot at $($data.level.map) (mevr vehicle: $($m.map) mode $($m.mode))" }
            Write-Output "on foot at $($m.map)"
        }
        # 2. The console's grants and the spec's own lines.
        foreach ($line in @(& python -I $combo console $path)) {
            if (-not $line) { continue }
            $reply = Ask $line
            Write-Output ("> {0}: {1}" -f $line, (($reply -split "`n" | Where-Object { $_ -notmatch '^> ' }) -join ' / '))
            Start-Sleep -Milliseconds 400
        }
        # 3. The equip.
        if ($data.equip) { Write-Output ("equip: " + (Equip $data.equip)) }
        # 4. The check.
        $status = JsonLine (Ask 'mevr qa status')
        if (-not $status) { throw 'no `mevr qa status` (is the mod built from this branch?)' }
        $status | Set-Content -LiteralPath (Join-Path $script:dir 'status.json') -Encoding utf8
        $check = & python -I $combo check $path --status (Join-Path $script:dir 'status.json')
        $checked = $LASTEXITCODE -eq 0
        $check | Set-Content -LiteralPath (Join-Path $script:dir 'check.json') -Encoding utf8
        foreach ($row in (($check -join "`n") | ConvertFrom-Json).rows) {
            Write-Output ("  {0} {1}: {2}" -f $(if ($row.ok) { 'ok  ' } elseif ($null -eq $row.ok) { '?   ' } else { 'MISS' }), $row.item, ($row.seen | ConvertTo-Json -Compress -Depth 4))
        }
        $shot = Child (Join-Path $W 'tools\snapshot.ps1') @('-Count', '1', '-Tag', "qa-$($data.id)")
        $shot.text | Set-Content -LiteralPath (Join-Path $script:dir 'snapshot.txt') -Encoding utf8
        # 5. The cast.
        $cast = 'not asked'
        if ($data.probe -eq 'cast' -and -not $NoCast -and $data.equip) {
            if ($Game -eq 'LE1') {
                $before = Wheel
                Ask 'mevr powerwheel aimhead on' | Out-Null
                # The lock takes a target once the hostiles are awake and within the gaze's cone: waited for, up to 10 s.
                $until = (Get-Date).AddSeconds(10)
                $turned = $false
                do {
                    Start-Sleep -Seconds 1
                    $lock = Ask 'mevr powerwheel lock'
                    # Nothing in the cone: turn toward the nearest pawn the scan lists beyond 3 m (the squad stands closer).
                    $eyes = [regex]::Match($lock, 'the eyes at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\)')
                    $near = @([regex]::Matches($lock, '
\s+(\S+) at \((-?[\d.]+), (-?[\d.]+), (-?[\d.]+)\): ([\d.]+) m') |
                        Where-Object { [double]$_.Groups[5].Value -gt 3 } | Sort-Object { [double]$_.Groups[5].Value }) | Select-Object -First 1
                    if (-not $turned -and $lock -match 'target nothing' -and $eyes.Success -and $near) {
                        $at = (JsonLine (Ask 'mevr qa status') | ConvertFrom-Json).place
                        $yaw = [Math]::Atan2([double]$near.Groups[3].Value - [double]$eyes.Groups[2].Value, [double]$near.Groups[2].Value - [double]$eyes.Groups[1].Value) * 180 / [Math]::PI
                        Ask ('mevr qa place {0:F0} {1:F0} {2:F0} {3:F1}' -f $at.x, $at.y, ($at.z + 5), $yaw) | Out-Null
                        $turned = $true
                    }
                } while ((Get-Date) -lt $until -and $lock -match 'target nothing')
                Ask 'mevr powerwheel push' | Out-Null
                Start-Sleep -Seconds 3
                $after = Wheel
                Ask 'mevr powerwheel aimhead off' | Out-Null
                $cast = "casts $($before.lock.casts) -> $($after.lock.casts); last '$($after.lock.lastCast)'; lock '$($after.lock.why)'"
                $castOk = $after.lock.casts -gt $before.lock.casts
            } else {
                $castArgs = @('-Holder', $Holder, '-Game', $Game, '-Only', 'push', '-OnlyPower', $data.equip)
                if ($Game -eq 'LE2' -and $data.level.map -eq 'BioP_ProFre') { $castArgs += '-Drone' }
                $text = (Child (Join-Path $run 'powers.ps1') $castArgs).text
                $text | Set-Content -LiteralPath (Join-Path $script:dir 'cast.txt') -Encoding utf8
                $line = @($text | Where-Object { "$_" -match '^(PASS|FAIL) .* by the lock and the push' }) | Select-Object -Last 1
                $cast = if ($line) { "$line" } else { "no push verdict: $(($text | Select-Object -Last 2) -join ' | ')" }
                $castOk = "$line" -like 'PASS*'
            }
            Write-Output "cast: $cast"
            $cast | Set-Content -LiteralPath (Join-Path $script:dir 'cast-verdict.txt') -Encoding utf8
            if (-not $castOk) { $checked = $false }
        }
        $verdict = if ($checked) { 'PASS' } else { 'FAIL' }
        $note = "cast: $cast"
    } catch {
        $note = "$_"
        Write-Output "error: $note"
    }
    $summary.Add("$verdict $($data.id): $note")
    if ($verdict -ne 'PASS' -and -not $KeepGoing) { break }
}
$summary | Set-Content -LiteralPath (Join-Path $Out 'summary.txt') -Encoding utf8
$summary | Write-Output
"results: $Out"

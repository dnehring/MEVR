# SPDX-License-Identifier: MIT
# One look at the machine for an agent or the owner: the game, its world, the builds installed and whether a commit is in
# them, who holds the game, the VR runtime, fresh crash reports, disk space. Always exits 0; reads only.
#
#   powershell -NoProfile -File tools\mevr-status.ps1
#   powershell -NoProfile -File tools\mevr-status.ps1 -Has 7605a70c     # is that commit in each game's installed build?
#   powershell -NoProfile -File tools\mevr-status.ps1 -Json             # the same as one JSON object, for scripts
#
# Why (research/93): agents asked these questions about 10,000 times by hand in seven weeks (is the game running 1,565, who
# holds the lock 1,023, which build is deployed 433, the world drawn 214, crash evidence 200 ...), and the owner asked "is it
# in my build?" 44 times in 17 sessions. What it doesn't cover: what the mod logged (tools/mevr-log.ps1), a game's state
# inside a level (tools/console.ps1 "mevr state"), the frame time (skill perf-measurement).
param([string]$Has = '', [switch]$Json)

$ErrorActionPreference = 'Continue'
. "$PSScriptRoot\common.ps1"
$repo = Split-Path $PSScriptRoot -Parent
$now = Get-Date
$report = [ordered]@{ at = $now.ToString('s') }
function Age([datetime]$t) {
    $s = ($now - $t).TotalSeconds
    if ($s -lt 120) { return "$([int]$s) s" } elseif ($s -lt 7200) { return "$([int]($s / 60)) min" } elseif ($s -lt 172800) { return "$([Math]::Round($s / 3600, 1)) h" }
    return "$([int]($s / 86400)) d"
}
function Git([string[]]$a) { $o = & git.exe -C $repo @a 2>$null; if ($LASTEXITCODE -eq 0) { return ($o -join "`n").Trim() } return $null }
$lines = New-Object System.Collections.Generic.List[string]
function Say([string]$s) { $lines.Add($s) }

# ---- The game -----------------------------------------------------------------------------------------------------------
$v = Get-MevrWorldVerdict
$report.game = [ordered]@{ state = $v.State; game = $v.Game; pid = $v.Pid; upS = [int]$v.ProcessSeconds; detail = $v.Detail }
$launcher = @(Get-Process MassEffectLauncher -ErrorAction SilentlyContinue)
$vr = @(Get-Process vrserver -ErrorAction SilentlyContinue)
Say ("game:     " + $(if ($v.State -eq 'no-game') { 'none running' } else { "$($v.Game) pid $($v.Pid), up $(Age $now.AddSeconds(-$v.ProcessSeconds)); $($v.State): $($v.Detail)" }) +
    $(if ($launcher) { "; the launcher runs (pid $($launcher[0].Id))" } else { '' }))
$tl = Get-MevrTestLoopStatus
if ($tl -and $v.State -ne 'no-game') {
    $bits = @()
    foreach ($k in 'recording', 'replay', 'framesRunning') { if ($tl.PSObject.Properties[$k]) { $bits += "$k=$($tl.$k | ConvertTo-Json -Compress -Depth 2)" } }
    if ($bits) { Say ("testloop: " + ($bits -join '; ')) }
}

# ---- The VR runtime -----------------------------------------------------------------------------------------------------
$fake = $null
$vrs = 'C:\Program Files (x86)\Steam\config\steamvr.vrsettings'
try { $j = Get-Content -Raw $vrs | ConvertFrom-Json; $fake = ($j.steamvr.PSObject.Properties['forcedDriver'] -and $j.steamvr.forcedDriver -eq 'null') } catch {}
$runtime = $null
try { $runtime = (Get-ItemProperty 'HKLM:\SOFTWARE\Khronos\OpenXR\1' -ErrorAction Stop).ActiveRuntime } catch {}
$report.vr = [ordered]@{ steamvrRunning = [bool]$vr; fakeHeadset = $fake; activeRuntime = $runtime }
Say ("vr:       SteamVR " + $(if ($vr) { 'running' } else { 'not running' }) + "; fake headset " + $(if ($fake) { 'ON (tools/fake-headset.ps1 -Off gives the owner his headset back)' } elseif ($fake -eq $false) { 'off' } else { 'unknown' }) +
    "; OpenXR runtime: $(if ($runtime) { Split-Path $runtime -Leaf } else { 'none set' })")

# ---- Who holds the game -------------------------------------------------------------------------------------------------
$locks = @()
foreach ($f in @(Get-ChildItem -LiteralPath $MevrDataDir -Filter '*.lock' -File -ErrorAction SilentlyContinue)) {
    $holder = ''; $since = $f.LastWriteTime; $cap = ''
    try {
        $c = Get-Content -Raw -LiteralPath $f.FullName | ConvertFrom-Json; $holder = "$($c.holder)$(if ($c.note) { " ($($c.note))" })"; if ($c.since) { $since = [datetime]$c.since }
        # The run lock's cap (tools/le2-halcyon-run/run-lock.ps1: the deadline the watchdog ends a run at).
        if ($c.PSObject.Properties['deadline'] -and $c.deadline) { $cap = "; cap in $([int](([datetime]$c.deadline) - $now).TotalMinutes) min (deadline $($c.deadline))" }
    } catch { $holder = (Get-Content -Raw -LiteralPath $f.FullName -ErrorAction SilentlyContinue) }
    $locks += [ordered]@{ lock = $f.Name; holder = "$holder".Trim(); since = $since.ToString('s'); age = Age $since; cap = $cap }
}
$slot = Join-Path $MevrDataDir 'game-slot\lock.json'
if (Test-Path -LiteralPath $slot) { $locks += [ordered]@{ lock = 'game-slot'; holder = (Get-Content -Raw $slot | ConvertFrom-Json).holder; since = (Get-Item $slot).LastWriteTime.ToString('s'); age = Age (Get-Item $slot).LastWriteTime } }
$report.locks = $locks
if ($locks) {
    foreach ($l in $locks) { Say "lock:     $($l.lock) held by $($l.holder) for $($l.age)$($l.cap)$(if ($v.State -eq 'no-game') { ' (no game running: stale? ask its holder before breaking it)' })" }
} else { Say 'lock:     the game is free (no run lock, no game slot)' }
# The deploy claim (tools/deploy-claim.ps1): which agent owns deploying into the game folders while several work.
$claimFile = Join-Path $MevrDataDir 'deploy-owner.json'
if (Test-Path -LiteralPath $claimFile) {
    try {
        $c = Get-Content -Raw -LiteralPath $claimFile | ConvertFrom-Json
        $report.deployClaim = $c
        Say "deploy:   claimed by $($c.holder) for $(Age ([datetime]$c.since))$(if ($c.note) { ": $($c.note)" }) (tools/deploy-claim.ps1)"
    } catch {}
}
# The run lock's watchdog: a run it ended in the last 12 hours (run-watchdog.ps1).
$wd = Join-Path $MevrDataDir 'run-watchdog.json'
if (Test-Path -LiteralPath $wd) {
    try {
        $w = Get-Content -Raw -LiteralPath $wd | ConvertFrom-Json
        $report.watchdog = $w
        if ($w.state -eq 'tripped' -and ($now - [datetime]$w.at).TotalHours -lt 12) {
            Say "watchdog: ended '$($w.holder)''s run $(Age ([datetime]$w.at)) ago: $($w.why); $(@($w.actions) -join '; ')"
        }
    } catch {}
}

# ---- The builds installed -----------------------------------------------------------------------------------------------
$mainHead = Git @('rev-parse', 'main')
$hasFull = if ($Has) { Git @('rev-parse', '--verify', "$Has^{commit}") } else { $null }
if ($Has -and -not $hasFull) { Say "has:      no commit '$Has' in this repository" }
$root = $null
try { $root = (Find-MELEInstall).Root } catch { Say "install:  the game wasn't found ($($_.Exception.Message))" }
$report.installed = @()
if ($root) {
    foreach ($g in 'LE1', 'LE2', 'LE3') {
        $asiDir = Join-Path (Get-MELEBinDir $root $g) 'ASI'
        $asi = Join-Path $asiDir "${g}MEVR.asi"
        if (-not (Test-Path -LiteralPath $asi)) { Say "$($g.ToLower()):      not installed"; continue }
        $pv = (Get-Item -LiteralPath $asi).VersionInfo.ProductVersion
        $commit = ([regex]::Match("$pv", '\+([0-9a-f]{7,40})')).Groups[1].Value
        $entry = [ordered]@{ game = $g; version = $pv; commit = $commit; installed = (Get-Item $asi).LastWriteTime.ToString('s') }
        $where = ''
        if ($commit) {
            $full = Git @('rev-parse', '--verify', "$commit^{commit}")
            if ($full -and $mainHead) {
                $behind = Git @('rev-list', '--count', "$full..$mainHead")
                & git.exe -C $repo merge-base --is-ancestor $full $mainHead 2>$null; $onMain = ($LASTEXITCODE -eq 0)
                $entry.behindMain = [int]$behind; $entry.onMain = $onMain
                $where = if ($onMain) { if ([int]$behind -eq 0) { 'main itself' } else { "$behind commits behind main" } } else { 'NOT on main (a branch build)' }
                if ($hasFull) { & git.exe -C $repo merge-base --is-ancestor $hasFull $full 2>$null; $entry.has = ($LASTEXITCODE -eq 0); $where += "; has $($Has): $(if ($entry.has) { 'YES' } else { 'no' })" }
            } elseif (-not $full) { $where = 'its commit is not in this repository' }
        }
        $modpath = Join-Path $asiDir "${g}MEVR.modpath"
        $hot = ''
        if (Test-Path -LiteralPath $modpath) {
            $target = (Get-Content -Raw -LiteralPath $modpath).Trim()
            $entry.hotReload = $target
            $mt = if (Test-Path -LiteralPath $target) { "built $(Age (Get-Item $target).LastWriteTime) ago" } else { 'MISSING' }
            $hot = "; hot reload from $target ($mt)"
        } else { $hot = '; players'' build (no hot reload; request files need [Debug] requests = 1)' }
        $report.installed += $entry
        Say ("$($g.ToLower()):      $pv, installed $(Age (Get-Item $asi).LastWriteTime) ago, $where$hot")
    }
}

# ---- Request files and the players' build -------------------------------------------------------------------------------
$settings = Join-Path $MevrDataDir 'settings.ini'
if (Test-Path -LiteralPath $settings) {
    $section = ''; $req = @{}
    foreach ($l in Get-Content -LiteralPath $settings) {
        if ($l -match '^\s*\[([^\]]+)\]') { $section = $Matches[1]; continue }
        if ($section -match '^Debug(\.LE\d)?$' -and $l -match '^\s*requests\s*=\s*(\d)') { $req[$section] = $Matches[1] }
    }
    $report.requests = $req
    if ($req.Count) { Say ("requests: " + (($req.GetEnumerator() | Sort-Object Name | ForEach-Object { "[$($_.Name)] requests=$($_.Value)" }) -join ', ') + ' (a players'' build answers console/snapshot/replay requests only with 1)') }
}

# ---- Crash reports ------------------------------------------------------------------------------------------------------
$crashes = @()
foreach ($n in 'crash-breadcrumbs.txt', 'crash-firstchance.txt', 'crash-exit.txt') {
    $p = Join-Path $MevrDataDir $n
    if (Test-Path -LiteralPath $p) {
        $t = (Get-Item -LiteralPath $p).LastWriteTime
        $fresh = ($now - $t).TotalHours -lt 6
        $crashes += [ordered]@{ file = $n; written = $t.ToString('s'); fresh = $fresh }
        if ($fresh) { Say "crash:    $n written $(Age $t) ago: read it (skill crash-triage)" }
    }
}
$report.crashes = $crashes

# ---- The logs -----------------------------------------------------------------------------------------------------------
$report.logs = @()
if ($root) {
    foreach ($g in 'LE1', 'LE2', 'LE3') {
        $p = Join-Path (Get-MELEBinDir $root $g) "Logs\${g}MEVR.log"
        if (Test-Path -LiteralPath $p) { $i = Get-Item -LiteralPath $p; $report.logs += [ordered]@{ game = $g; path = $p; kb = [int]($i.Length / 1KB); written = $i.LastWriteTime.ToString('s') } }
    }
    $recent = $report.logs | Where-Object { ($now - [datetime]$_.written).TotalMinutes -lt 30 }
    if ($recent) { Say ("logs:     " + (($recent | ForEach-Object { "$($_.game) $($_.kb) KB, written $(Age ([datetime]$_.written)) ago" }) -join '; ') + ' (tools/mevr-log.ps1 -Game LEn: what is new since your last look)') }
}

# ---- Disk -----------------------------------------------------------------------------------------------------------------
$disks = @()
foreach ($d in 'C', 'H') {
    $drive = Get-PSDrive $d -ErrorAction SilentlyContinue
    if ($drive) { $gb = [Math]::Round($drive.Free / 1GB, 1); $disks += "${d}: $gb GB free$(if ($gb -lt 25) { ' (LOW: tools/prune-run-data.py --apply, tools/clean-worktrees.py --apply)' })" }
}
$report.disk = $disks
if ($disks) { Say ("disk:     " + ($disks -join '; ')) }

# ---- The owner's bug reports kept on this PC (development mode, research/101; tools/mevr-reports.ps1) --------------------
$inbox = Join-Path $env:LOCALAPPDATA 'MEVR\reports\inbox'
$reports = @(Get-ChildItem -LiteralPath $inbox -Directory -ErrorAction SilentlyContinue | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'report.json') })
if ($reports) {
    $unread = @($reports | Where-Object { -not (Test-Path -LiteralPath (Join-Path $_.FullName '.seen')) })
    Say ("reports:  {0} from the game's menu, {1} new (tools\mevr-reports.ps1){2}" -f $reports.Count, $unread.Count,
        $(if ($unread) { '; newest ' + ($unread | Sort-Object Name -Descending | Select-Object -First 1).Name } else { '' }))
}
if ($mainHead) { Say "main:     $($mainHead.Substring(0, 10)) $(Git @('log', '-1', '--format=%s', $mainHead))" }

if ($Json) { $report | ConvertTo-Json -Depth 6 } else { $lines }
exit 0

# SPDX-License-Identifier: MIT
# The round-cover fixture (research/86 section 10.10, docs/trilogy-plan.md T59): an enemy fully hidden behind real level geometry
# from the left hand (the lock's own scan says "behind cover from the ray", nothing locked) and from the eyes (the spot comes from
# `mevr powerwheel arc find`, hidden from the head and 0.5 m round it), then a push of each power with nothing locked. Each cast
# must seek it (the push's seek: "behind cover"), fly a curved way round it (game/PowerArc) and take effect on it: its health,
# shields or physics 1.2 game seconds after the cast (`mevr powerwheel arc`'s lastWatch), and on the sequels the game's own
# projectile, steered, going off on it (lastFlight). A cast whose enemy was in sight after all is reported so and tried again.
# Enemy first (research/86 section 10.11): the marker must show that enemy, behind cover, before the push, and the push take it:
# the push is `mevr powerwheel push marked`, which fires on the first tick the marker shows a hostile behind cover; the row's
# marker column is the status just before, and "took the marked one" the push's own line ("takes <enemy>, shown N s"). The first
# power's marker is snapshotted (<stamp>-left.png: the broken brackets with the arch).
#
# Run it inside an open stretch with the class's powers set up (the game must be the only one running, the run lock yours):
#   ME2: tools\le2-halcyon-run\prep.ps1, launch.ps1, load.ps1 (Save 4); tools\qa-combos\run.ps1 -Spec
#        tools\qa-combos\specs\le2-adept-biotics-audit.json -NoCast; then tools\power-arc-cover.ps1 -Game LE2 -Holder <you>
#        (an assault drone of the level's own factory moved behind the cover before each cast)
#   ME3: me3-combat.ps1's fight, the le3 adept spec, then -Game LE3 (a Cerberus trooper moved there)
#   ME1: inside a fake-headset session after specs\le1-biotics-audit.json: -Game LE1 (a mercenary spawned there: mevr spawnpawn)
# -Places "x y z; x y z": Shepard moved to each in turn until one has a spot behind cover within -FindM (UNC20's landing has none);
# -CoverPlaces N: the same 7 m from each of the level's N nearest CoverLinks, four ways (where the level's designers put cover).
# Results: <out>\cover.md (one row per cast: the scan, the seek, the way, the flight, the effect), <out>\console.txt, and both
# eyes' snapshots at -Moments game seconds after each cast (the game paused there; `-Moments ''` none).
param(
    [ValidateSet('LE1', 'LE2', 'LE3')][string]$Game = 'LE2',
    [Parameter(Mandatory)][string]$Holder,
    [string]$Powers = 'Throw,Pull,Warp',
    [double]$FindM = 16,
    [string]$Places = '',
    [int]$CoverPlaces = 0,        # no spot round the player: Shepard 7 m from each of the N nearest CoverLinks (four ways) in turn
    [int]$DensityPlaces = 0,      # ... or dropped 8 m beside each of the N densest mesh cells (`mevr density`: buildings, rocks)
    [string]$Enemy = '',          # `mevr instances` query "<Package.Class> <text>" (sequels); ME1: the spawnpawn ActorType
    [string]$Spawn = '',          # sequels, none alive: the level's spawners to fire, a `mevr instances` query (ME2: the drone factories)
    [string]$Template = '',       # sequels, still none: a pawn archetype to spawn at the spot (`mevr spawnarch`), a `mevr instances` query
    [string]$Moments = '0.25,0.50',
    [int]$Tries = 4,
    [double]$CooldownS = 12.0,
    [string]$Out = ''
)
$ErrorActionPreference = 'Stop'
$W = (Resolve-Path "$PSScriptRoot\..").Path
$exe = "MassEffect" + $Game.Substring(2)
# Only into our own game: the request files reach whatever game runs, another session's included.
$others = @('MassEffect1', 'MassEffect2', 'MassEffect3') | Where-Object { $_ -ne $exe }
if (-not (Get-Process $exe -ErrorAction SilentlyContinue) -or (Get-Process $others -ErrorAction SilentlyContinue)) {
    throw "$exe is not the one game running: no requests sent"
}
$lock = Get-Content (Join-Path $env:LOCALAPPDATA 'MEVR\game-run.lock') -Raw -ErrorAction SilentlyContinue | ConvertFrom-Json
if (-not $lock -or $lock.holder -ne $Holder) { throw "the game run lock isn't '$Holder''s ($($lock.holder)): no requests sent" }
if (-not $Enemy) {
    $Enemy = switch ($Game) {
        'LE2' { 'SFXGame.SFXPawn SFXPawn_AssaultDrone' }
        'LE3' { 'SFXGame.SFXPawn TheWorld' }   # whoever the spawners made (Cerberus troopers, centurions...)
        'LE1' { 'BIOA_UNC_C.Mercenary.MIN_MercenaryHumanMaleRocketSoldier' }
    }
}
if (-not $Spawn -and $Game -eq 'LE2') { $Spawn = 'SFXGame.SFXSeqAct_AIFactory Drone_Combat_A' }
if (-not $Template -and $Game -eq 'LE3') { $Template = 'SFXGame.SFXPawn Archetypes.Cerberus.AssaultTrooper' }
if (-not $Out) {
    $root = Join-Path $env:LOCALAPPDATA 'MEVR\arc-cover'
    if ($Game -ne 'LE1') {
        $current = Join-Path $env:LOCALAPPDATA ("MEVR\sessions\{0}-current.json" -f $Game.ToLowerInvariant())
        if (Test-Path -LiteralPath $current) { $root = (Get-Content -LiteralPath $current -Raw | ConvertFrom-Json).session }
    }
    $Out = Join-Path $root ('arc-cover-' + (Get-Date -Format 'HHmmss'))
}
New-Item -ItemType Directory -Force $Out | Out-Null
$shots = Join-Path $env:LOCALAPPDATA 'MEVR\snapshots'
$inv = [Globalization.CultureInfo]::InvariantCulture
$MomentList = @($Moments -split '[,\s]+' | Where-Object { $_ } | ForEach-Object { [double]::Parse($_, $inv) })

function Ask([string]$command, [int]$timeout = 10) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds $timeout 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath (Join-Path $Out 'console.txt') -Value "> $command`n$joined`n"
    return $joined
}
# Several lines in one request: the game runs them in the same tick.
function AskTogether([string[]]$commands, [int]$timeout = 10) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') @commands -TimeoutSeconds $timeout 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath (Join-Path $Out 'console.txt') -Value "> $($commands -join ' | ')`n$joined`n"
    return $joined
}
function Tool([string]$tool, [string[]]$arguments) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W "tools\$tool") @arguments
}
function Json([string]$text, [string]$prefix = '') {
    $i = $text.IndexOf('{')
    if ($i -lt 0) { return $null }
    try { return $text.Substring($i) | ConvertFrom-Json } catch { return $null }
}
function Status {
    $s = Json (Ask 'mevr powerwheel status')
    if (-not $s) { throw 'no power wheel status (is the mod up?)' }
    return $s
}
function Arc { return Json (Ask 'mevr powerwheel arc') }
function Norm([string]$name) { return ($name -replace '[^A-Za-z0-9]', '').ToLowerInvariant() }
function Place {
    $q = Json (Ask 'mevr qa status')
    if (-not $q) { throw 'no mevr qa status' }
    return $q.place
}
function Shot([string]$tag) {
    $started = Get-Date
    Tool 'snapshot.ps1' @('-Count', '1', '-Tag', $tag) | Out-Null
    return Get-ChildItem -LiteralPath $shots -Filter '*.json' -ErrorAction SilentlyContinue |
        Where-Object { $_.LastWriteTime -ge $started.AddSeconds(-1) } | Sort-Object LastWriteTime | Select-Object -Last 1
}
function Equip([int]$index) {
    Ask 'mevr powerwheel open' | Out-Null
    Start-Sleep -Milliseconds 1200
    Ask "mevr powerwheel pick $index" | Out-Null
    Start-Sleep -Milliseconds 600
    Ask 'mevr powerwheel equip' | Out-Null
    Start-Sleep -Milliseconds 1200
    return Status
}
# A spot behind cover round the player: @{ yaw; x; y; z; m; way } or $null.
function Find {
    $text = Ask "mevr powerwheel arc find $FindM" 20
    $m = [regex]::Match($text, 'yaw (-?\d+) deg, the point \((-?\d+), (-?\d+), (-?\d+)\) ([\d.]+) m out behind cover: (.*?) \(\d+ points')
    if (-not $m.Success) { return @{ none = $text } }
    return @{ yaw = [double]$m.Groups[1].Value; x = [double]$m.Groups[2].Value; y = [double]$m.Groups[3].Value
        z = [double]$m.Groups[4].Value; m = [double]::Parse($m.Groups[5].Value, $inv); way = $m.Groups[6].Value }
}
function Face([double]$yaw) {
    $at = Place
    Ask ('mevr qa place {0:F0} {1:F0} {2:F0} {3:F1}' -f $at.x, $at.y, ($at.z + 5), $yaw) | Out-Null
    Start-Sleep -Milliseconds 800
}
# The enemy at the spot: the sequels move one of the level's (the n-th alive one, by try), ME1 spawns one there. Its name or $null.
$script:factory = 0
$script:gone = @()     # enemies the scan no longer lists (dead, dormant): never moved again
$script:markerShot = $null
function PutEnemy($spot, [int]$try, [double]$dropUnits) {
    $z = $spot.z - $dropUnits
    if ($Game -eq 'LE1') {
        $text = Ask ("mevr spawnpawn {0} 1 {1} 0 hostile" -f $Enemy, $spot.m.ToString('0.0', $inv))
        $m = [regex]::Match($text, '(\w+_\d+)')
        if (-not $m.Success) { return $null }
        # Spawned at Shepard's height along his facing: put on the spot itself (one fell 14 m off a ledge there, 32 degrees
        # below the hand's ray).
        $listed = Ask ("mevr instances Engine.Pawn {0}" -f $m.Groups[1].Value)
        $k = [regex]::Match($listed, '\n\[(\d+)\] \S+ \S+\.' + [regex]::Escape($m.Groups[1].Value) + '\b')
        if ($k.Success) { Ask ('mevr setloc {0} {1:F0} {2:F0} {3:F0}' -f $k.Groups[1].Value, $spot.x, $spot.y, $z) | Out-Null }
        Start-Sleep -Milliseconds 400
        return $m.Groups[1].Value
    }
    $list = Ask "mevr instances $Enemy"
    $found = @([regex]::Matches($list, '\n\[(\d+)\] \S+ (\S+?)( \(of \S+\))? at (-?\d+) (-?\d+) (-?\d+)') |
        Where-Object { $_.Groups[2].Value -match '\.TheWorld\.' -and $_.Groups[2].Value -notmatch 'Player|Hench' -and $script:gone -notcontains (($_.Groups[2].Value -split '\.')[-1]) })
    if ($found.Count -eq 0 -and $Spawn) {
        # None alive: the level's own spawners make more (-Spawn: Save 4's drone factories; a factory runs out after a use or two,
        # so the next one each time, every one at most once a call). ME3's loaded saves have no live encounter at all.
        $factories = @([regex]::Matches((Ask "mevr instances $Spawn"), '\n\[(\d+)\] ') | ForEach-Object { $_.Groups[1].Value })
        for ($k = 0; $k -lt $factories.Count -and $found.Count -eq 0; ++$k) {
            [Console]::Out.WriteLine(("  spawner {0}: {1}" -f $factories[$script:factory % $factories.Count], (Ask "mevr activate $($factories[$script:factory % $factories.Count]) 0")))
            ++$script:factory
            Start-Sleep -Seconds 4
            $list = Ask "mevr instances $Enemy"
            $found = @([regex]::Matches($list, '\n\[(\d+)\] \S+ (\S+?)( \(of \S+\))? at (-?\d+) (-?\d+) (-?\d+)') |
                Where-Object { $_.Groups[2].Value -match '\.TheWorld\.' -and $_.Groups[2].Value -notmatch 'Player|Hench' -and $script:gone -notcontains (($_.Groups[2].Value -split '\.')[-1]) })
            if ($factories.Count -gt 1) { $factories = @([regex]::Matches((Ask "mevr instances $Spawn"), '\n\[(\d+)\] ') | ForEach-Object { $_.Groups[1].Value }) }
        }
    }
    if ($found.Count -eq 0 -and $Template) {
        # Still none: one spawned at the spot from a pawn archetype in memory (`mevr spawnarch`; ME3's loaded saves carry the
        # fight's archetypes without the fight).
        $templates = @([regex]::Matches((Ask "mevr instances $Template"), '\n\[(\d+)\] \S+ (\S+)') |
            Where-Object { $_.Groups[2].Value -notmatch '\.TheWorld\.' })
        if ($templates.Count -gt 0) {
            # Spawned with the push armed for the marker (`push marked`: the first tick the marker shows a hostile behind cover):
            # with its AI a trooper walked into sight within a second of a move (and once seen it stays locked through cover),
            # without it it's nobody's enemy. The push's line says what the marker showed and for how long.
            $made = AskTogether @(('mevr spawnarch {0} {1:F0} {2:F0} {3:F0} {4:F0}' -f $templates[0].Groups[1].Value, $spot.x, $spot.y, $z,
                ($spot.yaw + 180)), 'mevr powerwheel push marked 1.5')
            [Console]::Out.WriteLine("  $made")
            $m = [regex]::Match($made, 'mevr spawnarch: \S+ (\S+) from')
            if ($m.Success) { $script:pushed = $true; return ($m.Groups[1].Value -split '\.')[-1] }
        }
    }
    if ($found.Count -eq 0) { return $null }
    $pick = $found[$try % $found.Count]
    Ask ('mevr setloc {0} {1:F0} {2:F0} {3:F0}' -f $pick.Groups[1].Value, $spot.x, $spot.y, $z) | Out-Null
    Start-Sleep -Milliseconds 350
    return ($pick.Groups[2].Value -split '\.')[-1]
}
# The lock's scan for that enemy: 'behind', 'sight', 'absent' (dead, dormant, out of the scan) and whether anything is locked.
function Scan([string]$name) {
    $text = Ask 'mevr powerwheel lock'
    $target = if ($text -match 'target ([^;\s]+)') { $Matches[1] } else { '?' }
    $line = ($text -split "`n" | Where-Object { $name -and $_ -match [regex]::Escape($name) + ' at ' } | Select-Object -First 1)
    $state = if (-not $line) { 'absent' } elseif ($line -match 'behind cover from the ray') { 'behind' } elseif ($line -match 'in sight of the ray') { 'sight' } else { 'not hostile' }
    return @{ target = $target; state = $state; line = ($line -replace '^\s+', '') }
}

$report = New-Object System.Collections.Generic.List[string]
$report.Add("# Round cover with the enemy hidden, $Game, $(Get-Date -Format 'yyyy-MM-dd HH:mm')")
$report.Add('')
$report.Add('Each cast: a push with nothing locked at an enemy behind cover (research/86 section 10.10).')
$report.Add('')

Ask 'mevr powerwheel biotics off' | Write-Output
Start-Sleep -Seconds 2
if ($MomentList.Count -gt 0) {
    $freeze = ($MomentList | ForEach-Object { $_.ToString('0.###', $inv) }) -join ' '
    Ask "mevr powerwheel freeze $freeze" | Write-Output
}

# The spot: round the player, else at each of -Places in turn, else 7 m from the level's own cover (-CoverPlaces).
$spot = Find
$candidates = @($Places -split ';' | Where-Object { $_.Trim() })
if (-not $spot.ContainsKey('yaw') -and $CoverPlaces -gt 0) {
    $here = Place
    $links = @([regex]::Matches((Ask 'mevr instances Engine.CoverLink'), '\n\[\d+\] \S+ \S+ at (-?\d+) (-?\d+) (-?\d+)') | ForEach-Object {
            [pscustomobject]@{ x = [double]$_.Groups[1].Value; y = [double]$_.Groups[2].Value; z = [double]$_.Groups[3].Value } } |
        Sort-Object { [Math]::Pow($_.x - $here.x, 2) + [Math]::Pow($_.y - $here.y, 2) } | Select-Object -First $CoverPlaces)
    "cover links near: $($links.Count)"
    foreach ($l in $links) {
        foreach ($d in @(@(700, 0), @(-700, 0), @(0, 700), @(0, -700))) {
            $candidates += ('{0:F0} {1:F0} {2:F0}' -f ($l.x + $d[0]), ($l.y + $d[1]), ($l.z + 50))
        }
    }
}
if (-not $spot.ContainsKey('yaw') -and $DensityPlaces -gt 0) {
    # Shepard dropped from 4 m above the meshes' mean height (god mode: he lands) 8 m beside each dense cell.
    $cells = @([regex]::Matches((Ask 'mevr density 3000'), '(\d+) meshes at (-?\d+) (-?\d+) \(mean z (-?\d+)\)') | Select-Object -First $DensityPlaces)
    "dense cells: $($cells.Count)"
    foreach ($m in $cells) {
        $x = [double]$m.Groups[2].Value; $y = [double]$m.Groups[3].Value; $z = [double]$m.Groups[4].Value
        foreach ($d in @(@(800, 0), @(-800, 0), @(0, 800), @(0, -800))) {
            $candidates += ('{0:F0} {1:F0} {2:F0}' -f ($x + $d[0]), ($y + $d[1]), ($z + 400))
        }
    }
}
$c = 0
while (-not $spot.ContainsKey('yaw') -and $c -lt $candidates.Count) {
    $p = @($candidates[$c].Trim() -split '\s+' | ForEach-Object { [double]::Parse($_, $inv) })
    ++$c
    $moved = Ask ('mevr qa place {0:F0} {1:F0} {2:F0} 0' -f $p[0], $p[1], $p[2])
    if ($moved -match 'refused') { continue }
    Start-Sleep -Seconds 2
    $spot = Find
    "  from ($($candidates[$c - 1])): $(if ($spot.ContainsKey('yaw')) { "a spot $($spot.m) m out" } else { 'none' })"
}
if (-not $spot.ContainsKey('yaw')) {
    "no spot behind cover: $($spot.none)"
    $report.Add("No spot behind cover within $FindM m: $($spot.none)")
    $report | Set-Content -LiteralPath (Join-Path $Out 'cover.md') -Encoding utf8
    return
}
Face $spot.yaw
$again = Find
if ($again.ContainsKey('yaw')) { $spot = $again }
"spot: yaw $($spot.yaw), ($($spot.x), $($spot.y), $($spot.z)) $($spot.m) m out: $($spot.way)"
$report.Add("Spot: Shepard facing yaw $($spot.yaw) deg; the enemy at ($($spot.x), $($spot.y), $($spot.z)), $($spot.m) m out; the way found " +
    "from the head: $($spot.way).")
$report.Add('')
$report.Add('| power | enemy | hand''s scan | lock | marker before the push | seek | way | flight | effect |')
$report.Add('|---|---|---|---|---|---|---|---|---|')

Ask 'mevr powerwheel open' | Out-Null
Start-Sleep -Milliseconds 1500
$roster = @((Status).roster)
Ask 'mevr powerwheel close' | Out-Null
Start-Sleep -Milliseconds 800
"roster ($($roster.Count)): $($roster -join ', ')"
$wanted = @($Powers -split '[,\s]+' | Where-Object { $_ } | ForEach-Object { Norm $_ })
$results = @()

try {
    foreach ($want in $wanted) {
        $i = [array]::FindIndex([object[]]$roster, [Predicate[object]] { param($r) (Norm $r).Contains($want) })
        if ($i -lt 0) { "no $want on the wheel"; continue }
        $power = [string]$roster[$i]
        "== $power"
        $s = Equip $i
        "equipped '$($s.equipped)'"
        $seconds = [int](40 + 12 * $MomentList.Count * $Tries)
        $recording = Join-Path $Out ("arm-{0:00}.mevrrec" -f $i)
        & python (Join-Path $W 'tools\make-power-recording.py') $recording --seconds $seconds --yaw 0 'lhand:0.5:1.0:-0.20,-0.10,-0.45' `
            ("lrest:{0}:{1}" -f ($seconds - 2), ($seconds - 1)) | Out-Null
        if ($LASTEXITCODE) { throw 'the recording failed' }
        Tool 'replay.ps1' @('-Path', $recording, '-Inputs') | Out-Null
        Start-Sleep -Seconds 2
        $row = $null
        for ($try = 0; $try -lt $Tries -and -not $row; ++$try) {
            $drop = if ($try -ge 2) { 60 } else { 0 }     # the later tries a crouched height (more of the cover)
            $arcBefore = Arc
            $before = Status
            $script:pushed = $false
            $marker = ''
            $name = PutEnemy $spot $try $drop
            if (-not $name) { "  try ${try}: no enemy to put there"; Start-Sleep -Seconds 2; continue }
            if ($script:pushed) {
                # Spawned and pushed in one tick (ME3's template): the seek says whether it was hidden; the next try or power
                # spawns a fresh one (this one's AI walks it out of the cover).
                $script:gone += $name
                $scan = @{ target = '(not asked: spawned with the push armed)'; state = 'spawned'; line = '(spawned behind the cover, the push armed for the marker)' }
                $marker = '(spawned with the push armed for the marker: the push''s line says what it showed)'
                "  try ${try}: $name spawned with the push armed for the marker"
            } else {
                $scan = Scan $name
                if ($scan.target -notin @('nothing', '?', $name)) {
                    # An earlier cast's enemy, thrown into sight, holds the lock: moved 60 m behind Shepard, out of the way.
                    $other = $scan.target
                    $listed = Ask ("mevr instances Engine.Pawn {0}" -f $other)
                    $k = [regex]::Match($listed, '\n\[(\d+)\] \S+ \S+\.' + [regex]::Escape($other) + '\b')
                    if ($k.Success) {
                        $here = Place
                        $r = ($spot.yaw + 180) * [Math]::PI / 180
                        Ask ('mevr setloc {0} {1:F0} {2:F0} {3:F0}' -f $k.Groups[1].Value, ($here.x + 6000 * [Math]::Cos($r)), ($here.y + 6000 * [Math]::Sin($r)),
                            ($here.z + 200)) | Out-Null
                        "  try ${try}: $other (an earlier cast's) held the lock: moved out of the way"
                        Start-Sleep -Milliseconds 3800
                        $scan = Scan $name
                    }
                }
                if ($scan.state -eq 'behind' -and $scan.target -eq $name) {
                    # Seen on its way there (ME1's spawn is along Shepard's facing, then moved): the lock holds it through
                    # cover for lockCoverS (3 s); let that run out.
                    "  try ${try}: $name behind cover but still locked from before: the cover lock left to run out"
                    Start-Sleep -Milliseconds 3800
                    $scan = Scan $name
                }
                "  try ${try}: $name; scan: $($scan.state) ($($scan.line)); locked: $($scan.target)"
                if ($scan.state -eq 'absent') { $script:gone += $name }
                if ($scan.state -ne 'behind' -or $scan.target -ne 'nothing') { Start-Sleep -Milliseconds 500; continue }
                if (-not $script:markerShot) {
                    $json = Shot ('arccover-{0}-marker' -f (Norm $power))
                    if ($json) { $script:markerShot = $json.FullName -replace '\.json$', '-left.png'; "  the marker: $script:markerShot" }
                }
                $arcBefore = Arc
                $before = Status
                $marker = '{0}: {1}{2}' -f $before.lock.pick, $before.lock.sought, $(if ($before.lock.soughtHidden) { ' (behind cover)' } else { '' })
                "  the marker shows $marker"
                Ask 'mevr powerwheel push marked 2' | Out-Null
            }
            $deadline = (Get-Date).AddSeconds(4)
            do { Start-Sleep -Milliseconds 200; $s = Status } while ($s.lock.casts -le $before.lock.casts -and (Get-Date) -lt $deadline)
            $cast = $s.lock.lastCast
            if ($s.lock.casts -le $before.lock.casts) { "  not cast: $cast"; continue }
            "  cast: $cast"
            # Both eyes at each frozen moment.
            $seen = $before.castFreeze.freezes
            $pictures = @()
            for ($k = 0; $k -lt $MomentList.Count; ++$k) {
                $deadline = (Get-Date).AddSeconds(8)
                do { Start-Sleep -Milliseconds 200; $s = Status } while ($s.castFreeze.freezes -le $seen -and (Get-Date) -lt $deadline)
                if ($s.castFreeze.freezes -le $seen) { "  no freeze at $($MomentList[$k]) s"; break }
                $seen = $s.castFreeze.freezes
                Start-Sleep -Milliseconds 300
                $json = Shot ('arccover-{0}-{1:00}' -f (Norm $power), $k)
                if ($json) { $pictures += ($json.FullName -replace '\.json$', '-left.png') }
                $null = Ask 'pause'
            }
            # The effect: 1.2 game seconds after the cast (and the flight's end on the sequels).
            $deadline = (Get-Date).AddSeconds(20)
            do { Start-Sleep -Milliseconds 400; $a = Arc } while ($a.watchSerial -le $arcBefore.watchSerial -and (Get-Date) -lt $deadline)
            Start-Sleep -Milliseconds 600
            $a = Arc
            $seek = if ($a.seeks -gt $arcBefore.seeks) { $a.lastSeek } else { '(no seek: the cast was on a lock)' }
            $flight = if ($Game -eq 'LE1') { '(ME1: the bolt only)' } elseif ($a.lastFlight -ne $arcBefore.lastFlight) { $a.lastFlight } else { '(no steered flight)' }
            $watch = if ($a.watchSerial -gt $arcBefore.watchSerial) { $a.lastWatch } else { '(no watch)' }
            $row = [pscustomobject]@{
                power = $power; enemy = $name; scan = $scan.line; lock = $scan.target; marker = $marker; seek = $seek; way = $a.lastPlan
                flight = $flight; watch = $watch; pictures = ($pictures -join ' ')
                hidden = $seek -match 'behind cover'; curved = $seek -match ': round '
                tookMarked = $seek -match ('takes ' + [regex]::Escape($name) + ', shown')
                wentOff = $flight -match 'on its target|went off'; effect = $watch -match 'it reacted|it''s gone'
            }
            "  marker: $marker"
            "  seek: $seek"
            "  flight: $flight"
            "  effect: $watch"
        }
        if ($row) {
            $results += $row
            $report.Add("| $($row.power) | $($row.enemy) | $($row.scan) | $($row.lock) | $($row.marker) | $($row.seek) | $($row.way) | $($row.flight) | $($row.watch) |")
        } else {
            $report.Add("| $power | - | no try found the enemy behind cover with nothing locked ($Tries tries) | | | | | | |")
        }
        Start-Sleep -Seconds 1
        Tool 'replay.ps1' @('-Stop') | Out-Null
        $deadline = (Get-Date).AddSeconds($CooldownS)
        do {
            Start-Sleep -Seconds 1
            $r = Ask 'mevr powerwheel roster'
            $busy = [regex]::Matches($r, '(\d+)% of its cooldown to go') | Where-Object { [int]$_.Groups[1].Value -gt 0 }
        } while (@($busy).Count -gt 0 -and (Get-Date) -lt $deadline)
    }
} finally {
    Ask 'mevr powerwheel freeze off' | Out-Null
    Ask 'mevr powerwheel biotics auto' | Out-Null
    Tool 'replay.ps1' @('-Stop') | Out-Null
    $report.Add('')
    foreach ($r in $results) {
        $report.Add("- $($r.power): hidden $($r.hidden), the push took the marked one $($r.tookMarked), curved $($r.curved), the game's " +
            "projectile on it $($r.wentOff), took effect $($r.effect); pictures: $($r.pictures)")
    }
    if ($script:markerShot) { $report.Add("- The marker before the first push: $script:markerShot") }
    $report | Set-Content -LiteralPath (Join-Path $Out 'cover.md') -Encoding utf8
    $results | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath (Join-Path $Out 'cover.json') -Encoding utf8
}
"results: $Out"

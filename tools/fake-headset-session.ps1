# SPDX-License-Identifier: MIT
# One unattended run in the game on the fake headset, with the machine put back after (research/69 "Heads at the drawn eyes";
# the skill `first-person-scene-audit`). In order: deploy a build, back up the ME1 saves and the ASI folder's inis, the fake
# headset on, the game through Steam, wait for a player in the world, run your script; then always, whatever happened: quit
# the game, the fake headset off, every save put back as it was (files the run made moved aside, never deleted), the inis put
# back, the installed build the deploy replaced put back (tools/installed-build.ps1: the ASI folder's files but the inis and the
# voice models; files the deploy added moved aside), the mod's log kept. Everything lands in
# %LOCALAPPDATA%\MEVR\sessions\<stamp>-<tag>.
#
#   tools/fake-headset-session.ps1 -Tag heads -Run my-run.ps1 [-BuildDir build-mono] [-NoDeploy] [-IgnoreSlot] [-Audit]
#   tools/fake-headset-session.ps1 -Tag heads -Command "tools\conversation-from-save.ps1 -All -Career John02 -Only 85 -Stances"
#   tools/fake-headset-session.ps1 -Restore <session folder>     the putting back alone (a run that was stopped half way)
#   tools/fake-headset-session.ps1 -RealHeadset -Tag tour -Command ...   the owner in the real headset (the headset tour):
#                                         the installed build, no fake headset, only the saves put back
#
# The run script is dot-sourced from the repository's root, with $Session (the session folder) and $Began (its start,
# yyyy-MM-ddTHH:mm:ss, for `--since`) set. -Audit prints `tools/conversation-stance.py --audit --since $Began` at the end.
# Refuses while the game runs. Deploying over a held game slot (tools/game-slot.ps1) needs -IgnoreSlot; this script never
# returns a slot. The players' build (build-mono) reads the test loop's request files (console.request, which every tool
# here talks through) only with `[Debug] requests = 1` in ASI\LE1MEVR.ini; the script stops before launching without it.
param(
    [string]$Tag = 'run',
    [string]$Run = '',
    [string]$Command = '',
    [string]$BuildDir = 'build-mono',
    [switch]$NoDeploy,
    [switch]$IgnoreSlot,
    [switch]$Audit,
    [int]$WaitSeconds = 180,
    [string]$Restore = '',
    # [Debug] calibrationKey in ASI\LE1MEVR.ini for the run (a controller type, or 'owner': calibration.ini's [Calibration] last,
    # read only; tools/owner-calibration.ps1): the null driver names no controller type. Development builds only; the inis
    # are put back after.
    [string]$CalibrationKey = '',
    # SteamVR's per-app resolution scale for ME1 during the run (percent of pixels; 0 leaves the player's): 100 gives the
    # null driver's full 2824x2880 eye, larger than the game's render, so the eye image takes the upscale path a Quest's does
    # (the shimmer A/B, 2026-11-23). fake-headset.ps1 -Off puts the player's value back.
    [int]$AppResolutionScale = 0,
    # The fake headset's driver (research/125): null (SteamVR's, 31 fps with nobody at the machine) or mevrfake (ours: a clock
    # for a vsync, the headset profile's rate and size).
    [ValidateSet('null', 'mevrfake')][string]$FakeDriver = 'null',
    [ValidatePattern('^[A-Za-z0-9_-]+$')][string]$HeadsetProfile = 'psvr2',
    # The owner in the real headset (the headset tour, research/113, tools/headset-tour.ps1): the build ME1 has installed (no
    # deploy), no fake headset, and the owner's settings and inis left as they are (what the owner changes in the menu stays);
    # only the saves are backed up and put back after. The request files must already be read ([Debug.LE1] requests = 1 in
    # settings.ini): the script refuses rather than write it. -Restore of such a session knows it (real-headset.txt).
    [switch]$RealHeadset
)
$ErrorActionPreference = 'Continue'
$repo = Split-Path -Parent $PSScriptRoot
Set-Location $repo
# The game folder (named so that a dot-sourced run script, which shares this scope, cannot replace it: a run script's
# $game = Get-Process ... once made the restore copy the sequels' inis over settings.ini, 2026-11-21).
$script:SessionGameDir = 'C:\Program Files (x86)\Steam\steamapps\common\Mass Effect Legendary Edition\Game\ME1'
$asi = Join-Path $script:SessionGameDir 'Binaries\Win64\ASI'
$saves = Join-Path $env:USERPROFILE 'Documents\BioWare\Mass Effect Legendary Edition\Save\ME1'
$log = Join-Path $script:SessionGameDir 'Binaries\Win64\Logs\LE1MEVR.log'

function Say([string]$text) { Write-Output ("{0} {1}" -f (Get-Date -Format HH:mm:ss), $text) }
. (Join-Path $PSScriptRoot 'installed-build.ps1')

function Put-Back([string]$session) {
    $real = Test-Path -LiteralPath (Join-Path $session 'real-headset.txt')
    # The game closed first: its quit through the console, then by force after 40 s.
    if (Get-Process MassEffect1 -ErrorAction SilentlyContinue) {
        & (Join-Path $PSScriptRoot 'launch-game.ps1') -Quit *> (Join-Path $session 'quit.log')
        $d = (Get-Date).AddSeconds(40)
        while ((Get-Process MassEffect1 -ErrorAction SilentlyContinue) -and (Get-Date) -lt $d) { Start-Sleep -Seconds 2 }
        if (Get-Process MassEffect1 -ErrorAction SilentlyContinue) {
            Get-Process MassEffect1 | Stop-Process -Force -Confirm:$false
            Start-Sleep -Seconds 3
            Say 'the game did not quit by itself: stopped'
        }
    }
    if (-not $real) {
        # A refusal here (another game running) must not skip the saves, the inis and the installed build below.
        try {
            & (Join-Path $PSScriptRoot 'fake-headset.ps1') -Off *> (Join-Path $session 'fake-off.log')
            Say ('fake headset: ' + ((Get-Content (Join-Path $session 'fake-off.log') | Where-Object { "$_" -match '\S' } | Select-Object -Last 1) -join ' '))
        } catch { Say "fake headset NOT turned off: $_" }
    }
    # The saves: changed files back from the backup, files the run made moved aside (a file the game just wrote can be busy
    # for a moment: docs/knowledge/gotchas/fresh-file-busy-for-a-moment).
    $kept = Join-Path $session 'backup\Save'
    $aside = Join-Path $session 'made-by-the-run'
    $restored = 0; $same = 0; $moved = 0
    foreach ($f in Get-ChildItem $kept -Recurse -File) {
        $rel = $f.FullName.Substring($kept.Length + 1)
        $live = Join-Path $saves $rel
        if ((Test-Path $live) -and (Get-FileHash $live).Hash -eq (Get-FileHash $f.FullName).Hash) { $same++; continue }
        New-Item -ItemType Directory -Force (Split-Path $live) | Out-Null
        Copy-Item -LiteralPath $f.FullName -Destination $live -Force
        $restored++; Say "save restored: $rel"
    }
    foreach ($f in Get-ChildItem $saves -Recurse -File) {
        $rel = $f.FullName.Substring($saves.Length + 1)
        if (Test-Path (Join-Path $kept $rel)) { continue }
        New-Item -ItemType Directory -Force (Split-Path (Join-Path $aside $rel)) | Out-Null
        $done = $false
        for ($try = 0; $try -lt 10 -and -not $done; $try++) {
            try { Move-Item -LiteralPath $f.FullName -Destination (Join-Path $aside $rel) -ErrorAction Stop; $done = $true }
            catch { Start-Sleep -Milliseconds 500 }
        }
        if ($done) { $moved++; Say "save made by the run, moved aside: $rel" } else { Say "STILL BUSY, left in place: $rel" }
    }
    Say "saves: $same unchanged, $restored restored, $moved moved aside to $aside"
    if ($real) {
        # The owner's own session: the inis, settings.ini and the installed build stay as the owner left them.
        if (Test-Path $log) { Copy-Item $log (Join-Path $session 'LE1MEVR.log') -Force }
        Say 'real headset: the settings and the installed build left as they are (only the saves put back)'
        return
    }
    foreach ($f in Get-ChildItem (Join-Path $session 'backup\ASI') -File -ErrorAction SilentlyContinue) {
        $live = Join-Path $asi $f.Name
        if (-not (Test-Path $live) -or (Get-FileHash $live).Hash -ne (Get-FileHash $f.FullName).Hash) {
            Copy-Item -LiteralPath $f.FullName -Destination $live -Force; Say "ini restored: $($f.Name)"
        }
    }
    # The installed build the deploy replaced (the game is closed by now): the owner's ME1 keeps what it had (2026-11-28).
    Say (Restore-InstalledBuild -AsiDir $asi -Kept (Join-Path $session 'backup\installed') -Aside (Join-Path $session 'made-by-the-deploy'))
    # The three games' settings.ini and the old files' taken copies (research/25 section 20): what the run's mod and host
    # wrote there goes, as the ASI folder's inis do. A run that made them (the first launch after the update) leaves none.
    $localKept = Join-Path $session 'backup\local'
    $mevrLocal = Join-Path $env:LOCALAPPDATA 'MEVR'
    if (Test-Path (Join-Path $localKept 'settings.ini')) {
        $live = Join-Path $mevrLocal 'settings.ini'
        if (-not (Test-Path $live) -or (Get-FileHash $live).Hash -ne (Get-FileHash (Join-Path $localKept 'settings.ini')).Hash) {
            Copy-Item -LiteralPath (Join-Path $localKept 'settings.ini') -Destination $live -Force; Say 'settings.ini restored'
        }
    } elseif (Test-Path (Join-Path $localKept 'no-settings.txt')) {
        if (Test-Path (Join-Path $mevrLocal 'settings.ini')) { Remove-Item -LiteralPath (Join-Path $mevrLocal 'settings.ini') -Force; Say 'settings.ini made by the run: removed' }
    }
    if (Test-Path (Join-Path $localKept 'settings-taken')) {
        Remove-Item -Recurse -Force (Join-Path $mevrLocal 'settings-taken') -ErrorAction SilentlyContinue
        Copy-Item -Recurse -Force (Join-Path $localKept 'settings-taken') (Join-Path $mevrLocal 'settings-taken')
    } elseif (Test-Path (Join-Path $localKept 'no-settings-taken.txt')) {
        Remove-Item -Recurse -Force (Join-Path $mevrLocal 'settings-taken') -ErrorAction SilentlyContinue
    }
    # The sequels' old inis, byte for byte (the settings migration marks them).
    $sequelInis = Join-Path $session 'backup\sequels'
    foreach ($pair in @(@('ME2', 'LE2'), @('ME3', 'LE3'))) {
        $kept = Join-Path $sequelInis "$($pair[1])MEVR.ini"
        $live = $null
        try { $live = Join-Path (Split-Path -Parent $script:SessionGameDir) ("{0}\Binaries\Win64\ASI\{1}MEVR.ini" -f $pair[0], $pair[1]) -ErrorAction Stop } catch {}
        if (-not $live -or -not $live.EndsWith("$($pair[1])MEVR.ini")) { Say "ini NOT restored: $($pair[1])MEVR.ini (no destination)"; continue }
        if ((Test-Path -LiteralPath $kept) -and (-not (Test-Path -LiteralPath $live) -or (Get-FileHash -LiteralPath $live).Hash -ne (Get-FileHash -LiteralPath $kept).Hash)) {
            Copy-Item -LiteralPath $kept -Destination $live -Force; Say "ini restored: $($pair[1])MEVR.ini"
        }
    }
    if (Test-Path $log) { Copy-Item $log (Join-Path $session 'LE1MEVR.log') -Force }
    Say ('the ASI in the game: ' + (Get-Item (Join-Path $asi 'LE1MEVR.asi')).VersionInfo.ProductVersion)
}

if ($Restore) {
    if (Get-Process MassEffect1 -ErrorAction SilentlyContinue) { Say 'the game runs: it is closed first' }
    Put-Back $Restore
    return
}
if (-not $Run -and -not $Command) { throw 'nothing to run: -Run <script> or -Command <line>' }
# Any of the three: a sequel running is another session's run (2026-12-04: a run started under an ME3 run deployed into ME1,
# then fake-headset.ps1 refused and nothing was put back). Take the run lock by hand around a run (run-lock.ps1 -Take).
if (Get-Process MassEffect1, MassEffect2, MassEffect3 -ErrorAction SilentlyContinue) { throw 'a trilogy game is running: not touching anything' }

# Old runs' folders, snapshots and perf captures go first (nothing else deleted them: 156 GB in a week, 2026-11-23).
try { & python (Join-Path $PSScriptRoot 'prune-run-data.py') --apply 2>&1 | ForEach-Object { Say "$_" } } catch { Say "prune: skipped ($($_.Exception.Message))" }

if ($RealHeadset -and ($CalibrationKey -or $AppResolutionScale -or $PSBoundParameters.ContainsKey('BuildDir'))) {
    throw '-RealHeadset plays the installed build as the owner has it: no -BuildDir, -CalibrationKey or -AppResolutionScale'
}
if ($RealHeadset) {
    $NoDeploy = $true
    $settingsFile = Join-Path $env:LOCALAPPDATA 'MEVR\settings.ini'
    $reads = $false
    if (Test-Path -LiteralPath $settingsFile) {
        $section = ''
        foreach ($line in [IO.File]::ReadAllLines($settingsFile)) {
            if ($line -match '^\s*\[([^\]]+)\]') { $section = $Matches[1].Trim() }
            elseif (($section -eq 'Debug' -or $section -eq 'Debug.LE1') -and $line -match '^\s*requests\s*=\s*1\s*$') { $reads = $true }
        }
    }
    $dev = Test-Path (Join-Path $script:SessionGameDir 'Binaries\Win64\ASI\LE1MEVR.modpath')
    if (-not $reads -and -not $dev) { throw 'the installed build reads no request files: add [Debug.LE1] requests = 1 to settings.ini first (the tour asks; it never writes the owner''s settings)' }
}
$Session = Join-Path $env:LOCALAPPDATA ("MEVR\sessions\{0}-{1}" -f (Get-Date -Format 'yyyy-MM-dd_HH-mm-ss'), $Tag)
New-Item -ItemType Directory -Force (Join-Path $Session 'backup\Save'), (Join-Path $Session 'backup\ASI') | Out-Null
Say "session: $Session"
if ($RealHeadset) { Set-Content -LiteralPath (Join-Path $Session 'real-headset.txt') -Value 'the owner in the real headset: only the saves are put back' }
if (-not $NoDeploy) {
    # What is installed now, kept before the deploy replaces it (Put-Back puts it back).
    Say ('the ASI before the deploy: ' + (Get-Item (Join-Path $asi 'LE1MEVR.asi') -ErrorAction SilentlyContinue).VersionInfo.ProductVersion)
    $keptFiles = Save-InstalledBuild -AsiDir $asi -Kept (Join-Path $Session 'backup\installed')
    Say "installed build kept: $keptFiles files (tools/installed-build.ps1)"
    $deployArgs = @{ Game = 'LE1'; BuildDir = $BuildDir }
    if ($IgnoreSlot) { $deployArgs.IgnoreSlot = $true }
    & (Join-Path $PSScriptRoot 'deploy-asi.ps1') @deployArgs *> (Join-Path $Session 'deploy.log')
    if (-not $?) { throw "the deploy failed: $(Join-Path $Session 'deploy.log')" }
}
Say ('the ASI in the game: ' + (Get-Item (Join-Path $asi 'LE1MEVR.asi')).VersionInfo.ProductVersion)
$mono = -not (Test-Path (Join-Path $script:SessionGameDir 'Binaries\Win64\ASI\LE1MEVR.modpath'))
# The players' build reads the request files only with [Debug] requests = 1. Since the settings moved to the shared
# %LOCALAPPDATA%\MEVR\settings.ini (2026-11-18, research/25 section 20) the game's own ASI\LE1MEVR.ini, marked shared, is read no
# more: its requests = 1 did nothing and every console request of a run went unanswered (2026-11-21,
# docs/knowledge/gotchas/players-build-requests-in-shared-settings.md). The run puts it in settings.ini's [Debug.LE1] (below,
# after that file's backup; Put-Back restores the file).
$sharedSettings = Join-Path (Join-Path $env:LOCALAPPDATA 'MEVR') 'settings.ini'
if ($mono -and -not (Test-Path $sharedSettings) -and -not (Select-String -Path (Join-Path $asi 'LE1MEVR.ini') -Pattern '^\s*requests\s*=\s*1' -Quiet)) {
    throw 'the players'' build reads no console requests without [Debug] requests = 1 in ASI\LE1MEVR.ini: add it, or deploy the development build'
}
Copy-Item -Recurse -Force (Join-Path $saves '*') (Join-Path $Session 'backup\Save')
Copy-Item -Force (Join-Path $asi '*.ini') (Join-Path $Session 'backup\ASI')
# The three games' settings.ini and the taken copies (research/25 section 20), put back by Put-Back.
$localKept = Join-Path $Session 'backup\local'
New-Item -ItemType Directory -Force $localKept | Out-Null
$mevrLocal = Join-Path $env:LOCALAPPDATA 'MEVR'
if (Test-Path (Join-Path $mevrLocal 'settings.ini')) { Copy-Item -Force (Join-Path $mevrLocal 'settings.ini') $localKept }
else { Set-Content -LiteralPath (Join-Path $localKept 'no-settings.txt') -Value 'none before the run' }
if ($mono -and (Test-Path $sharedSettings)) {
    $lines = [IO.File]::ReadAllLines($sharedSettings)
    $section = ''
    $have = $false
    foreach ($line in $lines) {
        if ($line -match '^\s*\[([^\]]+)\]') { $section = $Matches[1].Trim() }
        elseif (($section -eq 'Debug' -or $section -eq 'Debug.LE1') -and $line -match '^\s*requests\s*=\s*1\s*$') { $have = $true }
    }
    if (-not $have) {
        $out = New-Object System.Collections.Generic.List[string]
        $added = $false
        foreach ($line in $lines) {
            $out.Add($line)
            if (-not $added -and $line -match '^\s*\[Debug\.LE1\]\s*$') { $out.Add('requests=1'); $added = $true }
        }
        if (-not $added) { $out.Add(''); $out.Add('[Debug.LE1]'); $out.Add('requests=1') }
        [IO.File]::WriteAllLines($sharedSettings, $out, (New-Object Text.UTF8Encoding($false)))
        Say 'settings.ini: [Debug.LE1] requests = 1 for the run (the players'' build reads the request files only with it)'
    }
}
if (Test-Path (Join-Path $mevrLocal 'settings-taken')) { Copy-Item -Recurse -Force (Join-Path $mevrLocal 'settings-taken') (Join-Path $localKept 'settings-taken') }
else { Set-Content -LiteralPath (Join-Path $localKept 'no-settings-taken.txt') -Value 'none before the run' }
# The sequels' old files too: the host's first attach after the update takes ME2's and ME3's ASI\LE{2,3}MEVR.ini into
# settings.ini and marks them `[Settings] shared = 1`; a run that then removes the settings.ini it made must put them back,
# or the player's ME2/ME3 files stay marked with no shared file (2026-11-19, the coordinator's LE1 check).
$sequelInis = Join-Path $Session 'backup\sequels'
New-Item -ItemType Directory -Force $sequelInis | Out-Null
foreach ($pair in @(@('ME2', 'LE2'), @('ME3', 'LE3'))) {
    $file = Join-Path (Split-Path -Parent $script:SessionGameDir) ("{0}\Binaries\Win64\ASI\{1}MEVR.ini" -f $pair[0], $pair[1])
    if (Test-Path -LiteralPath $file) { Copy-Item -LiteralPath $file -Destination (Join-Path $sequelInis "$($pair[1])MEVR.ini") -Force }
}
if ($CalibrationKey) {
    if ($CalibrationKey -eq 'owner') {
        . (Join-Path $PSScriptRoot 'owner-calibration.ps1')
        $CalibrationKey = (Get-OwnerCalibration).Key
    }
    if ($CalibrationKey -notmatch '^[A-Za-z0-9_]+$') { throw "-CalibrationKey '$CalibrationKey' is not a controller type's key" }
    if ($mono) { Say 'warning: the players'' build ignores [Debug] calibrationKey: deploy a development build (-BuildDir build)' }
    Add-Type -Namespace MevrSession -Name Profile -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("kernel32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
public static extern bool WritePrivateProfileString(string section, string key, string value, string file);
'@
    # The game's old file (backed up above): the host takes its keys into this game's settings at attach.
    [void][MevrSession.Profile]::WritePrivateProfileString('Debug', 'calibrationKey', $CalibrationKey, (Join-Path $asi 'LE1MEVR.ini'))
    # Once that file is marked shared it is read no more (like `requests` above): settings.ini's [Debug.LE1] too, which
    # Put-Back restores.
    if (Test-Path -LiteralPath $sharedSettings) {
        $out = New-Object System.Collections.Generic.List[string]
        $added = $false
        foreach ($line in [IO.File]::ReadAllLines($sharedSettings)) {
            if ($line -match '^\s*calibrationKey\s*=') { continue }
            $out.Add($line)
            if (-not $added -and $line -match '^\s*\[Debug\.LE1\]\s*$') { $out.Add("calibrationKey=$CalibrationKey"); $added = $true }
        }
        if (-not $added) { $out.Add(''); $out.Add('[Debug.LE1]'); $out.Add("calibrationKey=$CalibrationKey") }
        [IO.File]::WriteAllLines($sharedSettings, $out, (New-Object Text.UTF8Encoding($false)))
    }
    Say "[Debug] calibrationKey = $CalibrationKey for the run"
}
$Began = Get-Date -Format 'yyyy-MM-ddTHH:mm:ss'
Say "began: $Began (backups in the session folder)"
try {
    if (-not $RealHeadset) { & (Join-Path $PSScriptRoot 'fake-headset.ps1') -On -Driver $FakeDriver -HeadsetProfile $HeadsetProfile -AppResolutionScale $AppResolutionScale *> (Join-Path $Session 'fake-on.log') }
    & (Join-Path $PSScriptRoot 'launch-game.ps1') -Steam *> (Join-Path $Session 'launch.log')
    $d = (Get-Date).AddSeconds($WaitSeconds); $state = ''
    while ((Get-Date) -lt $d) {
        $state = (& (Join-Path $PSScriptRoot 'console.ps1') 'mevr convo' 2>&1 | Where-Object { "$_" -match '\S' } | Select-Object -Last 1) -join ' '
        if ($state -match 'game mode (0|1)') { break }
        Start-Sleep -Seconds 4
    }
    Say "in the game: $state"
    if ($state -notmatch 'game mode (0|1)') { throw "no player in the world after $WaitSeconds s (see launch.log)" }
    if ($Run) { . (Resolve-Path $Run) } else { Invoke-Expression $Command }
}
catch { Say "the run stopped: $_" }
finally {
    Put-Back $Session
    if ($Audit) { & python -I (Join-Path $PSScriptRoot 'conversation-stance.py') --audit --since $Began }
    Say "done: $Session"
}

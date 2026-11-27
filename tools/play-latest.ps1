# SPDX-License-Identifier: MIT
# Builds the latest main and installs it on the games, for the owner to play: "give me a build of latest" in about two
# minutes instead of ten (2026-11-26).
#
#   powershell -File tools\play-latest.ps1                 # LE1, LE2 and LE3 from main
#   powershell -File tools\play-latest.ps1 -Games LE2 -Tests
#
# What makes it fast:
#   - one warm worktree for good (.claude\worktrees\play-latest, locked so clean-worktrees.py never removes it): only what
#     changed since the last time compiles (a fresh worktree compiles everything, about 6 minutes);
#   - only the targets an install uses (the game ASIs, MEVR-Setup, MEVR-Voice): none of the previews, benches and tests;
#   - tools/deploy-asi.ps1 straight into the game folders: no release package, no rig publish, no Setup run;
#   - the tests only with -Tests (every lane runs them before it lands on main).
# It is a development install, not a players' release: tools/package-release.ps1 and MEVR Setup are that.
#
# Before it installs: no game may run, the one-game-run lock (tools/le2-halcyon-run/run-lock.ps1) must be free and the
# worktree clean. The files it replaces (each game's ASI, its PDB, MEVR-Voice.dll, MEVR-Setup.exe) and the shared
# settings.ini and calibration.ini are copied to %LOCALAPPDATA%\MEVR\play-backup\<stamp> first; the newest 3 are kept.
# Afterwards (unless -NoClean) the repository's finished worktrees are removed (tools/clean-worktrees.py --apply
# --delete-branches: clean, on main, idle 12 h), so folders made for earlier builds don't pile up on H:.
param(
    [ValidateSet('LE1', 'LE2', 'LE3')] [string[]]$Games = @('LE1', 'LE2', 'LE3'),
    # What to build: a branch, tag or commit of the main checkout.
    [string]$Ref = 'main',
    # Also builds and runs the offline tests (ctest) before installing.
    [switch]$Tests,
    # Builds only; installs nothing.
    [switch]$NoInstall,
    # Leaves other finished worktrees alone.
    [switch]$NoClean,
    [string]$Worktree = ''
)

$ErrorActionPreference = 'Stop'
$began = Get-Date
function Step([string]$what) { Write-Output ("[{0,4} s] {1}" -f [int]((Get-Date) - $began).TotalSeconds, $what) }
# Windows PowerShell 5.1 turns a native tool's stderr into errors under 'Stop' (git's progress): check $LASTEXITCODE.
function Native([scriptblock]$block, [string]$what) {
    $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    try { & $block 2>&1 | ForEach-Object { "$_" } } finally { $ErrorActionPreference = $old }
    if ($LASTEXITCODE -ne 0) { throw "$what failed (exit $LASTEXITCODE)" }
}

# The main checkout, wherever this script runs from (a worktree's copy too).
$common = (& git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir).Trim()
$repo = Split-Path $common -Parent
if (-not $Worktree) { $Worktree = Join-Path $repo '.claude\worktrees\play-latest' }
$build = Join-Path $Worktree 'build-mono'

# ---- Nothing may be running --------------------------------------------------------------------------------------------
if (-not $NoInstall) {
    if (Get-Process MassEffect* -ErrorAction SilentlyContinue) { throw 'A game is running: quit it first (its ASI is locked while it runs).' }
    $lock = (& (Join-Path $repo 'tools\le2-halcyon-run\run-lock.ps1') -Status 2>&1 | Out-String)
    if ($lock -notmatch 'free') { throw "The one-game-run lock is held: $($lock.Trim())" }
}

# ---- The warm worktree at the ref ---------------------------------------------------------------------------------------
$commit = (& git -C $repo rev-parse --verify "$Ref^{commit}").Trim()
if ($LASTEXITCODE -ne 0 -or -not $commit) { throw "No commit '$Ref' in $repo" }
if (-not (Test-Path (Join-Path $Worktree '.git'))) {
    Step "making the build worktree $Worktree (the first time: a full build, about 6 minutes)"
    Native { git -C $repo worktree add --detach $Worktree $commit } 'git worktree add'
} else {
    $dirty = @(& git -C $Worktree status --porcelain)
    if ($dirty.Count -gt 0) { throw "$Worktree has changes ($($dirty.Count)); it is only for builds. Look at them (git -C `"$Worktree`" status) and clean it." }
    Native { git -C $Worktree checkout --quiet --detach $commit } 'git checkout'
}
# Locked for good, so tools/clean-worktrees.py keeps the warm build. Only when not locked yet: git refuses a second lock on
# stderr, which Windows PowerShell 5.1 turns into a terminating error under 'Stop' (gotchas/powershell-5-native-stderr).
$listed = (& git -C $repo worktree list --porcelain) -join "`n"
$entry = ($listed -split "`n`n" | Where-Object { $_ -match ('(?m)^worktree ' + [regex]::Escape(($Worktree -replace '\\', '/')) + '$') }) -join ''
if ($entry -notmatch '(?m)^locked') {
    & git -C $repo worktree lock --reason 'tools/play-latest.ps1: the warm build for play installs' $Worktree
}
Step "at $($commit.Substring(0, 10)) ($(& git -C $Worktree log -1 --format=%s))"

# Submodules from the main checkout's (no network).
foreach ($line in @(& git -C $Worktree config -f .gitmodules --get-regexp 'path$')) {
    $path = ($line -split ' ', 2)[1]
    Native { git -C $Worktree -c protocol.file.allow=always submodule update --init --reference (Join-Path $repo $path) -- $path } "submodule $path"
}
# The gitignored libraries and models, linked from the main checkout at the top or in external\ (where clean-worktrees.py
# removes links as links, never following them).
foreach ($dir in 'external\moonshine-voice', 'external\llama-cpp', 'external\openal-soft', 'models') {
    $from = Join-Path $repo $dir; $to = Join-Path $Worktree $dir
    if ((Test-Path $from) -and -not (Test-Path $to)) { cmd /c mklink /J "$to" "$from" | Out-Null; Step "linked $dir" }
}

# ---- Build -------------------------------------------------------------------------------------------------------------
if (-not (Test-Path (Join-Path $build 'CMakeCache.txt'))) {
    Step 'configuring build-mono (monolithic, the three games)'
    Native { cmake -S $Worktree -B $build -G 'Visual Studio 17 2022' -A x64 -DMEVR_HOT_RELOAD=OFF -DMEVR_BUILD_LE2=ON -DMEVR_BUILD_LE3=ON } 'configure'
}
$targets = @($Games | ForEach-Object { "MEVR-$_" }) + 'MEVR-Setup'
if (Test-Path (Join-Path $Worktree 'external\moonshine-voice\lib\moonshine.lib')) { $targets += 'MEVR-Voice' }
if ($Tests) { $targets += 'mevr-test-programs' }
Step "building $($targets -join ', ')"
$env:CL_MPCount = [Environment]::ProcessorCount
Native { cmake --build $build --config Release --parallel --target $targets -- /nodeReuse:false /p:EnforceProcessCountAcrossBuilds=false /v:minimal /nologo } 'build' |
    Where-Object { $_ -match 'error|warning C|-> .*\.(asi|exe|dll)$' }
if ($Tests) {
    Step 'running the tests'
    Native { ctest -C Release --test-dir $build -j 8 --output-on-failure } 'ctest' | Where-Object { $_ -match 'tests passed|tests failed|Failed|\*\*\*' }
}
if ($NoInstall) { Step 'built; nothing installed (-NoInstall)'; return }

# ---- Back up what is replaced, then install ----------------------------------------------------------------------------
. (Join-Path $Worktree 'tools\common.ps1')
$root = (Find-MELEInstall).Root
$backups = Join-Path $env:LOCALAPPDATA 'MEVR\play-backup'
$backup = Join-Path $backups (Get-Date -Format 'yyyy-MM-dd_HH-mm-ss')
New-Item -ItemType Directory -Force $backup | Out-Null
foreach ($f in 'settings.ini', 'calibration.ini') {
    $p = Join-Path $env:LOCALAPPDATA "MEVR\$f"; if (Test-Path $p) { Copy-Item $p $backup }
}
foreach ($game in $Games) {
    $asiDir = Join-Path (Get-MELEBinDir $root $game) 'ASI'
    $to = Join-Path $backup $game; New-Item -ItemType Directory -Force $to | Out-Null
    foreach ($f in "${game}MEVR.asi", "${game}MEVR.pdb", 'MEVR-Setup.exe', 'voice\MEVR-Voice.dll') {
        $p = Join-Path $asiDir $f; if (Test-Path $p) { Copy-Item $p $to }
    }
}
Get-ChildItem $backups -Directory | Sort-Object Name -Descending | Select-Object -Skip 3 | Remove-Item -Recurse -Force
Step "backed up to $backup"

$version = ([regex]::Match((Get-Content -Raw (Join-Path $Worktree 'CMakeLists.txt')), '(?m)^\s*project\(\s*MEVR\s+VERSION\s+(\d+\.\d+\.\d+)')).Groups[1].Value
foreach ($game in $Games) {
    & (Join-Path $Worktree 'tools\deploy-asi.ps1') -Game $game -BuildDir $build | Where-Object { $_ -match 'Deployed|unchanged|Installed' }
    $asi = Join-Path (Get-MELEBinDir $root $game) "ASI\${game}MEVR.asi"
    $shown = (Get-Item $asi).VersionInfo.ProductVersion
    if ($shown -notlike "$version+$($commit.Substring(0, 8))*") { throw "$game's installed ASI says $shown, not $version+$($commit.Substring(0, 10))" }
    Step "$game installed: $shown"
}

# ---- Clean up the folders earlier builds left ---------------------------------------------------------------------------
if (-not $NoClean) {
    $free = (Get-PSDrive (Split-Path $repo -Qualifier).TrimEnd(':')).Free
    & python (Join-Path $repo 'tools\clean-worktrees.py') --apply --delete-branches 2>&1 | Where-Object { "$_" -match '^removed|removed,' } | ForEach-Object { "$_" }
    $freed = ((Get-PSDrive (Split-Path $repo -Qualifier).TrimEnd(':')).Free - $free) / 1GB
    Step ("finished worktrees cleaned ({0:N1} GB freed)" -f $freed)
}
Step 'done: launch the game'

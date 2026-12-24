# SPDX-License-Identifier: MIT
# Builds one tree of this checkout the way CLAUDE.md says, and answers in one line. For every agent and lane (research/93).
#
#   powershell -NoProfile -File tools\build.ps1                          # build\ (LE1, hot reload), every target
#   powershell -NoProfile -File tools\build.ps1 -Tree build-trilogy      # the three games, hot reload
#   powershell -NoProfile -File tools\build.ps1 -Tree build-mono         # the players' build (monolithic)
#   powershell -NoProfile -File tools\build.ps1 -Target MEVR-LE2-mod -Tree build-trilogy
#   powershell -NoProfile -File tools\build.ps1 -Check                   # only what the changes since main need
#   powershell -NoProfile -File tools\build.ps1 -Tree build-trilogy -Test [-TestRegex mevr-tests]   # every target, then ctest
#   (-Test with -Target or -Check builds those and the test programs only, then runs ctest)
#
# What it does for you:
#   - a fresh worktree is set up first (tools/worktree-init.ps1) and a tree without a CMakeCache.txt is configured with its
#     flags (build: LE1; build-trilogy: -DMEVR_BUILD_LE2=ON -DMEVR_BUILD_LE3=ON; build-mono: those and -DMEVR_HOT_RELOAD=OFF);
#   - one build per tree at a time across sessions (a named mutex): a second waits instead of fighting over the PDBs
#     (C1041, LNK1104);
#   - while a game runs (or with -Low), Idle priority and only the CPU's efficiency cores (the upper half of the logical
#     processors on a CPU without them), every compiler and linker held there by the affinity mask, so the game keeps its
#     frame rate; otherwise every core. Idle priority alone was not enough: on 2026-12-10 two trees built at Idle across all
#     24 logical processors of the owner's i9-12900K (4 projects x 8 compilers each) took ME2 on the Normandy from 76 to
#     22 fps, every step of the render thread 3-4x slower with the same draws (the SMT siblings, the cache, the turbo);
#   - MSBuild's switches in the form every shell keeps (-nodeReuse:false, -p:EnforceProcessCountAcrossBuilds=false:
#     gotcha msbuild-cross-build-semaphore);
#   - the whole log in <tree>\mevr-build.log (and mevr-ctest.log), the errors alone on screen, and one last line
#       RESULT ok|fail tree=<tree> targets=<...> exit=<n> seconds=<s> log=<path> [tests=<passed>/<total>]
#     with the real exit code: never pipe a build through grep or head (the exit code and the errors get lost).
#   - -Check: the targets the changed files need (against main's merge base, plus uncommitted and untracked files): a
#     change under src/plugin, src/halcyon or src/loader builds the hosts, src/game, src/engine, src/core or src/ue3 the
#     mods (the host in build-mono), tests\ mevr-tests, src/install or tools/setup MEVR-Setup; nothing else builds nothing.
# Run it with run_in_background when it may take more than a minute and wait for the notification.
param(
    [string]$Tree = 'build',
    [string[]]$Target = @(),
    [switch]$Check,
    [switch]$Test,
    [string]$TestRegex = '',
    [switch]$Low,
    [int]$WaitS = 1800
)

$ErrorActionPreference = 'Stop'
$began = Get-Date
$top = Split-Path $PSScriptRoot -Parent
$treeDir = if ([IO.Path]::IsPathRooted($Tree)) { $Tree } else { Join-Path $top $Tree }
$treeName = Split-Path $treeDir -Leaf
$log = Join-Path $treeDir 'mevr-build.log'
function Seconds { [int]((Get-Date) - $began).TotalSeconds }
# cmd.exe finds nothing on a PATH past 8191 characters ('cmake' is not recognized, exit 9009), and a shell's PATH grows past
# that with folders that are gone (gotcha cmd-path-past-8191): keep the folders that exist, once each, for this run.
if ($env:PATH.Length -gt 8000) {
    # Directory.Exists, not Test-Path: Test-Path throws on a folder it may not read (WindowsApps) under Stop.
    $env:PATH = ($env:PATH -split ';' | Where-Object { $_ -and [IO.Directory]::Exists([Environment]::ExpandEnvironmentVariables($_)) } |
        Select-Object -Unique) -join ';'
}
# The logical processors a build may use while a game runs: the efficiency cores (the lowest efficiency class of group 0's
# CPU sets) on a hybrid CPU, else the upper half. A hex mask for cmd's start /affinity (children inherit it) and the count.
function Get-BuildCores {
    $all = [Math]::Min([Environment]::ProcessorCount, 64)
    $classes = @()
    try {
        if (-not ('MevrCpuSets' -as [type])) {
            Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class MevrCpuSets {
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool GetSystemCpuSetInformation(IntPtr info, uint length, out uint returned, IntPtr process, uint flags);
    // SYSTEM_CPU_SET_INFORMATION: Size at 0, Type at 4 (0: a CPU set), Group at 12, LogicalProcessorIndex at 14,
    // EfficiencyClass at 18. Group 0's logical processors only (-1: not reported).
    public static int[] Classes() {
        int[] classes = new int[64];
        for (int i = 0; i < 64; ++i) classes[i] = -1;
        uint need;
        GetSystemCpuSetInformation(IntPtr.Zero, 0, out need, IntPtr.Zero, 0);
        if (need == 0) return classes;
        IntPtr buf = Marshal.AllocHGlobal((int)need);
        try {
            if (!GetSystemCpuSetInformation(buf, need, out need, IntPtr.Zero, 0)) return classes;
            for (int off = 0; off < need; ) {
                int size = Marshal.ReadInt32(buf, off);
                if (size <= 0) break;
                if (Marshal.ReadInt32(buf, off + 4) == 0 && Marshal.ReadInt16(buf, off + 12) == 0) {
                    int lp = Marshal.ReadByte(buf, off + 14);
                    if (lp < 64) classes[lp] = Marshal.ReadByte(buf, off + 18);
                }
                off += size;
            }
        } finally { Marshal.FreeHGlobal(buf); }
        return classes;
    }
}
'@
        }
        $classes = [MevrCpuSets]::Classes()
    } catch { $classes = @() }
    $known = @(0..($all - 1) | Where-Object { $classes.Count -gt $_ -and $classes[$_] -ge 0 })
    $least = if ($known) { ($known | ForEach-Object { $classes[$_] } | Measure-Object -Minimum).Minimum } else { 0 }
    $most = if ($known) { ($known | ForEach-Object { $classes[$_] } | Measure-Object -Maximum).Maximum } else { 0 }
    if ($known.Count -eq $all -and $most -gt $least) {
        $picked = @($known | Where-Object { $classes[$_] -eq $least }); $what = 'efficiency cores'
    } else {
        $picked = @([int][Math]::Floor($all / 2)..($all - 1)); $what = 'the upper half of the logical processors'
    }
    [uint64]$mask = 0
    foreach ($i in $picked) { $mask = $mask -bor ([uint64]1 -shl $i) }
    [pscustomobject]@{ Mask = $mask.ToString('X'); Count = $picked.Count; What = "$($picked.Count) $what ($($picked[0])-$($picked[-1]))" }
}
# Runs one command line through a .cmd file (PowerShell 5.1 mangles quotes inside a native argument), its output to $out.
# -Idle: Idle priority, held to $script:buildCores' processors.
function Invoke-Cmd([string[]]$argv, [string]$out, [switch]$Idle) {
    $line = ($argv | ForEach-Object { if ($_ -match '[\s"&|<>^]') { '"' + $_ + '"' } else { $_ } }) -join ' '
    if ($Idle) { $line = 'start "" /b /low ' + $(if ($script:buildCores) { "/affinity $($script:buildCores.Mask) " } else { '' }) + '/wait ' + $line }
    $file = Join-Path $treeDir ('mevr-step-' + [Guid]::NewGuid().ToString('N').Substring(0, 8) + '.cmd')
    [IO.File]::WriteAllText($file, "@echo off`r`n$line > `"$out`" 2>&1`r`nexit /b %errorlevel%`r`n", [Text.Encoding]::Default)
    try { & cmd.exe /d /c "`"$file`""; return $LASTEXITCODE } finally { Remove-Item -LiteralPath $file -ErrorAction SilentlyContinue }
}
function Result([string]$verdict, [int]$code, [string]$targets, [string]$extra = '') {
    Write-Output ("RESULT $verdict tree=$treeName targets=$targets exit=$code seconds=$(Seconds) log=$log" + $(if ($extra) { " $extra" } else { '' }))
    exit $code
}

# ---- The checkout and the tree --------------------------------------------------------------------------------------
$init = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'worktree-init.ps1') -Worktree $top | Select-Object -Last 1
if ($init -notlike 'READY*') { Write-Output $init; Result 'fail' 2 '(none)' 'stage=worktree-init' }
New-Item -ItemType Directory -Force $treeDir | Out-Null
if (-not (Test-Path (Join-Path $treeDir 'CMakeCache.txt'))) {
    $flags = switch -Regex ($treeName) {
        '^build-mono' { @('-DMEVR_HOT_RELOAD=OFF', '-DMEVR_BUILD_LE2=ON', '-DMEVR_BUILD_LE3=ON') }
        '^build-trilogy' { @('-DMEVR_BUILD_LE2=ON', '-DMEVR_BUILD_LE3=ON') }
        default { @() }
    }
    Write-Output "configuring $treeName $($flags -join ' ')"
    $cfgLog = Join-Path $treeDir 'mevr-configure.log'
    $cfgCode = Invoke-Cmd (@('cmake', '-S', $top, '-B', $treeDir, '-G', 'Visual Studio 17 2022', '-A', 'x64') + $flags) $cfgLog
    if ($cfgCode -ne 0) {
        Get-Content $cfgLog | Select-String -Pattern 'CMake Error|error' | Select-Object -First 15 | ForEach-Object { "  $_" }
        $log = $cfgLog; Result 'fail' $cfgCode '(configure)' 'stage=configure'
    }
}

# ---- Which targets ----------------------------------------------------------------------------------------------------
function Has([string]$name) { Test-Path (Join-Path $treeDir "$name.vcxproj") }
$games = @('LE1', 'LE2', 'LE3') | Where-Object { Has "MEVR-$_" }
if ($Check) {
    $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    $base = (& git -C $top merge-base HEAD main 2>$null)
    $changed = @(& git -C $top diff --name-only $base 2>$null) + @(& git -C $top ls-files --others --exclude-standard 2>$null)
    $ErrorActionPreference = $old
    $changed = @($changed | Where-Object { $_ } | ForEach-Object { $_ -replace '\\', '/' } | Sort-Object -Unique)
    $mono = -not (Has 'MEVR-LE1-mod')
    $set = New-Object System.Collections.Generic.List[string]
    $hostChange = $changed | Where-Object { $_ -match '^src/(plugin|halcyon|loader)/' }
    $modChange = $changed | Where-Object { $_ -match '^src/(game|engine|core|ue3)/' }
    foreach ($g in $games) {
        if ($hostChange -or ($mono -and $modChange)) { $set.Add("MEVR-$g") }
        if ($modChange -and -not $mono -and (Has "MEVR-$g-mod")) { $set.Add("MEVR-$g-mod") }
    }
    if (($changed | Where-Object { $_ -match '^(tests/|src/core/)' }) -and (Has 'mevr-tests')) { $set.Add('mevr-tests') }
    if (($changed | Where-Object { $_ -match '^(src/install/|tools/setup/)' }) -and (Has 'MEVR-Setup')) { $set.Add('MEVR-Setup') }
    if (($changed | Where-Object { $_ -match '^src/loader/' }) -and (Has 'MEVR-Loader')) { $set.Add('MEVR-Loader') }
    $Target = @($set | Sort-Object -Unique)
    Write-Output "changed since main: $($changed.Count) files -> $(if ($Target) { $Target -join ', ' } else { 'nothing to build' })"
    if (-not $Target -and -not $Test) { Result 'ok' 0 '(none: no source change)' }
}
# A whole tree (no -Target, no -Check) with -Test is every target and then the tests: ALL_BUILD and mevr-test-programs (until
# 2026-11-28 it built only the test programs, so "the whole tree with -Test before landing" never built the games' ASIs).
$whole = -not $Check -and -not $Target
# A tree configured without the tests (build-trilogy here, 2026-11-29: MSB1009 "mevr-test-programs.vcxproj" doesn't exist) has
# no test-programs target: then only ctest runs, over what the tree has.
if ($Test -and (Has 'mevr-test-programs')) { $Target = @($Target) + 'mevr-test-programs' | Sort-Object -Unique }
if ($whole -and $Test) { $Target = @('ALL_BUILD') + @($Target) }
$targetText = if ($whole) { if ($Test) { 'ALL+tests' } else { 'ALL' } } else { $Target -join ',' }

# ---- One build per tree at a time -------------------------------------------------------------------------------------
$sha = [BitConverter]::ToString([Security.Cryptography.SHA1]::Create().ComputeHash([Text.Encoding]::UTF8.GetBytes($treeDir.ToLowerInvariant()))).Replace('-', '').Substring(0, 16)
$mutex = New-Object System.Threading.Mutex($false, "Local\mevr-build-$sha")
$owned = $false
try {
    try { $owned = $mutex.WaitOne(0) } catch [System.Threading.AbandonedMutexException] { $owned = $true }
    if (-not $owned) {
        Write-Output "another build of $treeName is running: waiting up to $WaitS s"
        try { $owned = $mutex.WaitOne([TimeSpan]::FromSeconds($WaitS)) } catch [System.Threading.AbandonedMutexException] { $owned = $true }
        if (-not $owned) { Result 'fail' 3 $targetText 'stage=wait (another build of this tree kept it)' }
    }

    # ---- Objects MSBuild wrongly calls up to date -----------------------------------------------------------------------
    # Its tracker leaves out every file under %APPDATA%, %LOCALAPPDATA% and %TEMP%, so in a tree there a changed header compiles
    # nothing (ME3's crash of 2026-12-24: gotchas/stale-objects-under-appdata). The check reads the #include lines itself (3 s).
    $stale = @(& python -I (Join-Path $PSScriptRoot 'stale-objects.py') $treeDir --fix)
    if ($LASTEXITCODE -ne 0) { $stale | Write-Output; Result 'fail' 4 $targetText 'stage=stale-objects' }
    if ($stale[-1] -notmatch ', 0 stale') { Write-Output $stale[-1] }

    # ---- Build --------------------------------------------------------------------------------------------------------
    $gameRuns = [bool](Get-Process MassEffect1, MassEffect2, MassEffect3 -ErrorAction SilentlyContinue)
    $cores = [Environment]::ProcessorCount
    $low = $Low -or $gameRuns
    $script:buildCores = if ($low) { Get-BuildCores } else { $null }
    # Held to its cores, two projects at a time each with a compiler per core: more would only queue on the same cores.
    $env:CL_MPCount = if ($low) { [Math]::Max(1, $script:buildCores.Count) } else { $cores }
    $cmd = @('cmake', '--build', $treeDir, '--config', 'Release')
    if ($Target) { $cmd += '--target'; $cmd += $Target }
    $cmd += @('--parallel', $(if ($low) { 2 } else { $cores }), '--', '-nodeReuse:false', '-p:EnforceProcessCountAcrossBuilds=false', '-v:minimal', '-nologo')
    Write-Output "building $treeName [$targetText]$(if ($low) { ' at Idle priority on ' + $script:buildCores.What + ' (' + $(if ($gameRuns) { 'a game runs' } else { '-Low' }) + ')' })"
    $code = Invoke-Cmd $cmd $log -Idle:$low
    $lines = Get-Content -LiteralPath $log -ErrorAction SilentlyContinue
    $errors = @($lines | Where-Object { $_ -match '\berror (C|LNK|MSB|RC|CS)\d+|fatal error|CMake Error|: error\b' } |
        ForEach-Object { ($_ -replace '\s*\[[^\]]+\.vcxproj\]\s*$', '').Trim() } | Select-Object -Unique)
    $built = @($lines | Where-Object { $_ -match '\.vcxproj -> ' }).Count
    if ($errors) {
        Write-Output "errors ($($errors.Count)):"
        $errors | Select-Object -First 25 | ForEach-Object { "  $_" }
        if ($errors.Count -gt 25) { "  ... $($errors.Count - 25) more in $log" }
    }
    if ($code -ne 0) {
        if (-not $errors) { $lines | Select-Object -Last 15 | ForEach-Object { "  $_" } }
        Result 'fail' $code $targetText "stage=build built=$built"
    }

    # ---- Tests --------------------------------------------------------------------------------------------------------
    if ($Test) {
        $ctestLog = Join-Path $treeDir 'mevr-ctest.log'
        $t = @('ctest', '-C', 'Release', '--test-dir', $treeDir, '-j', $(if ($low) { [string]$script:buildCores.Count } else { '8' }), '--output-on-failure')
        if ($TestRegex) { $t += @('-R', $TestRegex) }
        $tcode = Invoke-Cmd $t $ctestLog -Idle:$low
        $tl = Get-Content -LiteralPath $ctestLog -ErrorAction SilentlyContinue
        $summary = $tl | Where-Object { $_ -match 'tests passed|tests failed' } | Select-Object -Last 1
        $failedNames = @($tl | Where-Object { $_ -match '^\s+\d+ - \S+ \((Failed|Timeout|Not Run|SEGFAULT|Exception)' } | ForEach-Object { $_.Trim() })
        Write-Output "tests: $summary"
        $failedNames | ForEach-Object { "  $_" }
        $m = [regex]::Match("$summary", '(\d+)% tests passed, (\d+) tests failed out of (\d+)')
        $tests = if ($m.Success) { "tests=$([int]$m.Groups[3].Value - [int]$m.Groups[2].Value)/$($m.Groups[3].Value)" } else { 'tests=?' }
        $log = $ctestLog
        if ($tcode -ne 0) { Result 'fail' $tcode $targetText "stage=test built=$built $tests" }
        Result 'ok' 0 $targetText "built=$built $tests"
    }
    Result 'ok' 0 $targetText "built=$built"
} finally {
    if ($owned) { $mutex.ReleaseMutex() }
    $mutex.Dispose()
}

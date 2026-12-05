# SPDX-License-Identifier: MIT
# Offline tests for the existing load runner. No game, request files or personal saves touched.
$ErrorActionPreference = 'Stop'
Import-Module "$PSHOME\Modules\Microsoft.PowerShell.Management\Microsoft.PowerShell.Management.psd1" -ErrorAction Stop
Import-Module "$PSHOME\Modules\Microsoft.PowerShell.Utility\Microsoft.PowerShell.Utility.psd1" -ErrorAction Stop
. "$PSScriptRoot\session-common.ps1"
. "$PSScriptRoot\load-common.ps1"
$count = 0
function Check([bool]$Value) { if (-not $Value) { throw 'Assertion failed' } }
function Reject([scriptblock]$Action) { try { & $Action | Out-Null } catch { return }; throw 'Expected refusal' }
function Case([string]$Name, [scriptblock]$Action) { & $Action; $script:count++; "PASS $Name" }
Case 'runner and helpers parse' {
    foreach ($name in @('load', 'load-common', 'test-load')) {
        $tokens = $null; $errors = $null
        [Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot "$name.ps1"), [ref]$tokens, [ref]$errors) | Out-Null
        Check (-not $errors)
    }
}
Case 'normal descriptor types and manual index' {
    $manual = Get-LoadDescriptor test_career 'Save_0031.pcsav'
    Check ($manual.index -eq 31 -and $manual.type -eq 0)
    foreach ($entry in @(@('QuickSave', 1), @('AutoSave', 2), @('ChapterSave', 3))) {
        $d = Get-LoadDescriptor test_career ($entry[0] + '.pcsav')
        Check ($d.index -eq -1 -and $d.type -eq $entry[1])
    }
}
Case 'imports paths injection and malformed types refused' {
    foreach ($name in @('LegendSave.pcsav', 'NewGamePlusSave.pcsav', 'Export.pcsav', 'Save_-1.pcsav', 'Save_999999999999.pcsav', 'Save_0031.txt', 'other\Save_0031.pcsav')) {
        Reject { Get-LoadDescriptor test $name }
    }
    foreach ($career in @('two words', 'test;quit', "test`nquit", '..', 'x/y', "test'name")) { Reject { Get-LoadDescriptor $career 'Save_0031.pcsav' } }
}
Case 'LE3 Legend checkpoint keeps its native descriptor and remains unavailable on LE2' {
    $d = Get-LoadDescriptor test_career 'LegendSave.pcsav' LE3
    Check ($d.name -ceq 'LegendSave' -and $d.index -eq -1 -and $d.type -eq 5)
    Check ((Get-LoadDescriptor test_career 'legendsave.PCSAV' LE3).name -ceq 'LegendSave')
    Reject { Get-LoadDescriptor test_career 'LegendSave.pcsav' LE2 }
    foreach ($name in @('Export.pcsav', 'NewGamePlusSave.pcsav', 'LegendSave_1.pcsav', 'other\LegendSave.pcsav')) {
        Reject { Get-LoadDescriptor test_career $name LE3 }
    }
    Check (-not (Test-LoadDescriptor $d (ConvertFrom-LoadDescriptor "mevr savedesc: career 'test_career' save 'LegendSave' index -1 type 4")))
}
Case 'exact descriptor matching does not trust queue acknowledgement' {
    $expected = Get-LoadDescriptor test_career 'Save_0031.pcsav'
    $text = "mevr savedesc: career 'test_career' save 'Save_0031' index 31 type 0"
    Check (Test-LoadDescriptor $expected (ConvertFrom-LoadDescriptor $text))
    Check (-not (Test-LoadDescriptor $expected (ConvertFrom-LoadDescriptor ($text -replace 'index 31', 'index 32'))))
    Check (-not (Test-LoadDescriptor $expected (ConvertFrom-LoadDescriptor ($text -replace 'test_career', 'other'))))
    Check (-not (ConvertFrom-LoadDescriptor "mevr load: queued career 'test_career' save 'Save_0031' index 31 type 0"))
}
$legacy = 'mevr state: world World BioP_Nor.TheWorld; pawn BioPawn BioP_Nor.Player at (1, 2, 3); game mode 0'
Case 'legacy LE2 preserved while LE3 needs identities' {
    Check (Test-LoadGameplay (ConvertFrom-LoadState $legacy LE2))
    Check (-not (ConvertFrom-LoadState $legacy LE3))
    Check (-not (ConvertFrom-LoadState ($legacy + '; junk') LE2))
}
$one = ConvertFrom-LoadState ($legacy + '; worldId 0x100; pawnId 0x200') LE3
Case 'same-world native reload needs observed identity change' {
    $same = ConvertFrom-LoadState ($legacy + '; worldId 0X100; pawnId 0x200') LE3
    Check (-not (Test-LoadTransition $one $same LE3))
    $new = ConvertFrom-LoadState ($legacy + '; worldId 0x300; pawnId 0x400') LE3
    Check (Test-LoadTransition $one $new LE3)
    Check (Test-LoadGameplay $new)
    Check (-not (Test-LoadTransition (ConvertFrom-LoadState $legacy LE2) (ConvertFrom-LoadState $legacy LE2) LE2))
    Check (Test-LoadTransition (ConvertFrom-LoadState ($legacy -replace 'BioP_Nor', 'BioP_Title') LE2) (ConvertFrom-LoadState $legacy LE2) LE2)
}
Case 'transient absence is evidence of transition but never gameplay' {
    $empty = ConvertFrom-LoadState 'mevr state: world None; pawn None; game mode none; worldId 0x0; pawnId 0x0' LE3
    Check (Test-LoadTransition $one $empty LE3)
    Check (-not (Test-LoadGameplay $empty))
    Check (-not (Test-LoadGameplay (ConvertFrom-LoadState ($legacy -replace 'mode 0', 'mode 10') LE2)))
    Check (-not (Test-LoadGameplay (ConvertFrom-LoadState ($legacy + '; worldId 0x100; pawnId 0x0') LE3)))
}
Case 'a save landing on a wheel is answered after the wait, then gameplay decides (ME3 Save_0090, the docking ride)' {
    $wheelText = 'mevr state: world World BioP_CitHub.TheWorld; pawn SFXPawn_Player BioP_CitHub.Player at (1, 2, 3); game mode 7; worldId 0x300; pawnId 0x400'
    $atWheel = ConvertFrom-LoadState $wheelText LE3
    Check (Test-LoadWheel $atWheel)
    Check (-not (Test-LoadGameplay $atWheel))
    Check (-not (Test-LoadWheel (ConvertFrom-LoadState ($wheelText -replace 'mode 7', 'mode 0') LE3)))
    Check (-not (Test-LoadWheel (ConvertFrom-LoadState 'mevr state: world None; pawn None; game mode 7; worldId 0x0; pawnId 0x0' LE3)))
    $t0 = [DateTime]::Parse('2026-11-29T12:00:00Z').ToUniversalTime()
    $w = New-LoadWheel 0
    # Before the load's transition a wheel is the old world's: never answered.
    Check ((Get-LoadWheelAction $w $atWheel $false $t0 6 $true) -eq 'none')
    # The loaded save's descriptor first, then the wait, then the pick.
    Check ((Get-LoadWheelAction $w $atWheel $true $t0 6 $false) -eq 'descriptor')
    Check ((Get-LoadWheelAction $w $atWheel $true $t0.AddSeconds(1) 6 $true) -eq 'wait')
    Check ((Get-LoadWheelAction $w $atWheel $true $t0.AddSeconds(5.9) 6 $true) -eq 'wait')
    Check ((Get-LoadWheelAction $w $atWheel $true $t0.AddSeconds(6) 6 $true) -eq 'pick')
    # A line still playing: no wheel up, the whole wait again.
    $r = Update-LoadWheel $w 'conversation world: no wheel up (mevr convo pick <position> picks only on a wheel)' $t0.AddSeconds(6) 6
    Check (-not $r.picked -and $null -eq $r.next)
    Check ((Get-LoadWheelAction $w $atWheel $true $t0.AddSeconds(8) 6 $true) -eq 'wait')
    Check ((Get-LoadWheelAction $w $atWheel $true $t0.AddSeconds(12) 6 $true) -eq 'pick')
    # Position 0 not on this wheel: its first position, at the next poll.
    $r = Update-LoadWheel $w 'conversation world: no wheel location holds position 0 (the locations hold: -1 2 -1 1 -1 -1)' $t0.AddSeconds(12) 6
    Check (-not $r.picked -and $r.next -eq 1 -and $w.position -eq 1)
    Check ((Get-LoadWheelAction $w $atWheel $true $t0.AddSeconds(13) 6 $true) -eq 'pick')
    $r = Update-LoadWheel $w 'conversation world: picked position 1 at wheel location 3: called' $t0.AddSeconds(13) 6
    Check ($r.picked -and (Test-LoadWheelAnswered $w) -and $w.picks.Count -eq 3)
    Check ($w.picks[2].command -ceq 'mevr convo pick 1')
    # The ride's load and the arrival: no wheel, the normal gameplay checks take over.
    $ride = ConvertFrom-LoadState 'mevr state: world None; pawn None; game mode none; worldId 0x0; pawnId 0x0' LE3
    Check ((Get-LoadWheelAction $w $ride $true $t0.AddSeconds(14) 6 $true) -eq 'none')
    $arrived = ConvertFrom-LoadState ($wheelText -replace 'mode 7', 'mode 0' -replace '0x300', '0x500' -replace '0x400', '0x600') LE3
    Check ((Get-LoadWheelAction $w $arrived $true $t0.AddSeconds(30) 6 $true) -eq 'none')
    Check (Test-LoadGameplay $arrived)
    # A second wheel after the ride waits its own time.
    Check ((Get-LoadWheelAction $w $atWheel $true $t0.AddSeconds(31) 6 $true) -eq 'wait')
    # -WheelPick -1 never picks, and a wheel that never takes a reply stops being asked after 12 tries.
    $never = New-LoadWheel -1
    Check ((Get-LoadWheelAction $never $atWheel $true $t0.AddSeconds(600) 6 $true) -eq 'none')
    $stubborn = New-LoadWheel 0
    Get-LoadWheelAction $stubborn $atWheel $true $t0 0 $true | Out-Null
    for ($i = 0; $i -lt 12; $i++) { Update-LoadWheel $stubborn 'conversation world: no wheel up (x)' $t0 0 | Out-Null }
    Check ((Get-LoadWheelAction $stubborn $atWheel $true $t0.AddSeconds(60) 0 $true) -eq 'wait')
    # A console that didn't answer (null reply) is no pick.
    Check (-not (ConvertFrom-LoadPickReply '' 0).picked)
    Check (-not (ConvertFrom-LoadPickReply 'conversation world: picked position 0 at wheel location 2: not called' 0).picked)
}
Case 'a save that writes its own save as it loads: its descriptor taken only with -AutosaveAtLoad, same career, unnamed' {
    $expected = [pscustomobject]@{ career = 'John_12_Vanguard_021024_46e6e39'; name = 'Save_0090'; index = 90; type = 0 }
    $exact = ConvertFrom-LoadDescriptor "mevr savedesc: career 'John_12_Vanguard_021024_46e6e39' save 'Save_0090' index 90 type 0"
    $auto = ConvertFrom-LoadDescriptor "mevr savedesc: career 'John_12_Vanguard_021024_46e6e39' save '' index -1 type 3"
    $other = ConvertFrom-LoadDescriptor "mevr savedesc: career 'John_32_Vanguard_261126_4c6fa39' save '' index -1 type 2"
    $named = ConvertFrom-LoadDescriptor "mevr savedesc: career 'John_12_Vanguard_021024_46e6e39' save 'Save_0031' index 31 type 0"
    Check ((Test-LoadDescriptorAccepted $expected $exact $false) -ceq 'exact')
    Check ((Test-LoadDescriptorAccepted $expected $exact $true) -ceq 'exact')
    Check ($null -eq (Test-LoadDescriptorAccepted $expected $auto $false))   # never by default (the guard as it was)
    Check ((Test-LoadDescriptorAccepted $expected $auto $true) -ceq 'autosave at load')
    Check ($null -eq (Test-LoadDescriptorAccepted $expected $other $true))   # another career's save: refused
    Check ($null -eq (Test-LoadDescriptorAccepted $expected $named $true))   # another named save of the career: refused
    Check ($null -eq (Test-LoadDescriptorAccepted $expected $null $true))
}
Case 'a fixture by id: its runner slot, the career token checked, the committed table names ME3 citadel-gameplay' {
    $base = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\build-runner-tests'))
    $dir = Join-Path $base ([Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory $dir | Out-Null
    try {
        $json = Join-Path $dir 'arrivals.json'
        $table = [ordered]@{ LE3 = @(
            [ordered]@{ id = 'gameplay'; fixture = [ordered]@{ from = '%LOCALAPPDATA%\MEVR\beta-fixtures\ME3\x.pcsav'; career = 'Some_Career_1'; slot = 990 } },
            [ordered]@{ id = 'player-slot'; fixture = [ordered]@{ from = 'x'; career = 'Some_Career_1'; slot = 31 } },
            [ordered]@{ id = 'bad-career'; fixture = [ordered]@{ from = 'x'; career = 'two words'; slot = 991 } },
            [ordered]@{ id = 'state'; fixture = [ordered]@{ from = 'x'; career = 'Some_Career_1'; slot = 992; state = 100 } },
            [ordered]@{ id = 'ride'; save = 'Some_Career_1\Save_0090.pcsav'; route = @('mevr convo pick 0') }) }
        [IO.File]::WriteAllText($json, ($table | ConvertTo-Json -Depth 5))
        $f = Get-LoadFixture 'gameplay' LE3 $json
        Check ($f.file -ceq 'Save_0990.pcsav' -and $f.career -ceq 'Some_Career_1' -and $f.from -eq (Join-Path $env:LOCALAPPDATA 'MEVR\beta-fixtures\ME3\x.pcsav'))
        foreach ($id in @('player-slot', 'bad-career', 'state', 'ride', 'missing')) { Reject { Get-LoadFixture $id LE3 $json } }
        Reject { Get-LoadFixture 'gameplay' LE2 $json }
        $real = Get-LoadFixture 'citadel-gameplay' LE3 (Join-Path $PSScriptRoot '..\scene-reach-arrivals.json')
        Check ($real.file -ceq 'Save_0990.pcsav' -and $real.from -like '*\MEVR\beta-fixtures\ME3\citadel-gameplay.pcsav')
    } finally {
        $resolved = [IO.Path]::GetFullPath($dir)
        if (-not $resolved.StartsWith($base + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Unsafe test cleanup path' }
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
Case 'LE3 mode flags must be actual true booleans' {
    $session = [pscustomobject]@{ desktopDump = $true; engineProbe = $true; engineRequests = $true }
    Assert-LoadMode $session LE3
    foreach ($flag in @('desktopDump', 'engineProbe', 'engineRequests')) {
        $session.$flag = 'true'; Reject { Assert-LoadMode $session LE3 }
        $session.$flag = $false; Reject { Assert-LoadMode $session LE3 }
        $session.$flag = $true
    }
    Reject { Assert-LoadMode ([pscustomobject]@{}) LE3 }
    Assert-LoadMode ([pscustomobject]@{}) LE2
}
Case 'the real headset loads only a stretch recorded so (the headset tour)' {
    $real = [pscustomobject]@{ desktopDump = $false; engineProbe = $false; engineRequests = $false; rendererPreview = $false; realHeadset = $true }
    Assert-LoadMode $real LE2 $false $true
    Assert-LoadMode $real LE3 $false $true
    Reject { Assert-LoadMode $real LE2 }                 # a fake-headset load on the owner's stretch
    Reject { Assert-LoadMode $real LE3 $true $true }     # with the preview
    Reject { Assert-LoadMode ([pscustomobject]@{}) LE2 $false $true }
    $real.desktopDump = $true; Reject { Assert-LoadMode $real LE3 $false $true }; $real.desktopDump = $false
    $real.realHeadset = 'true'; Reject { Assert-LoadMode $real LE2 $false $true }
}
Case 'wrong game reused PID wrong path and changed start refused' {
    $when = [DateTime]::Parse('2026-01-01T00:00:00Z').ToUniversalTime()
    $record = [pscustomobject]@{ pid = 42; path = 'C:\synthetic\MassEffect3.exe'; startedUtc = $when.ToString('o') }
    $process = [pscustomobject]@{ Id = 42; Path = $record.path; StartTime = $when }
    Assert-LoadProcessSet @($process) $record $record.path
    Reject { Assert-LoadProcessSet @() $record $record.path }
    Reject { Assert-LoadProcessSet @($process, $process) $record $record.path }
    Reject { Assert-LoadProcessSet @($process) $record 'C:\synthetic\MassEffect2.exe' }
    $process.StartTime = $when.AddSeconds(1)
    Reject { Assert-LoadProcessSet @($process) $record $record.path }
    $process.StartTime = $when; $process.Id = 43
    Reject { Assert-LoadProcessSet @($process) $record $record.path }
}
Case 'single request echo rejects stale or unrelated reply' {
    Check ((ConvertFrom-LoadReply "> mevr state`n$legacy`n" 'mevr state') -eq $legacy)
    Reject { ConvertFrom-LoadReply "> mevr savedesc`n$legacy" 'mevr state' }
    Reject { ConvertFrom-LoadReply "> mevr state`n$legacy`n> quit`nOK" 'mevr state' }
    Reject { ConvertFrom-LoadReply $legacy 'mevr state' }
}

Case 'preview load requires explicit mode and matching JSON booleans' {
    $s=[pscustomobject]@{desktopDump=$false;engineProbe=$false;engineRequests=$false;rendererPreview=$true}
    Assert-LoadMode $s LE3 $true
    Reject { Assert-LoadMode $s LE3 }
    Reject { Assert-LoadMode $s LE2 $true }
    foreach ($flag in @('desktopDump','engineProbe','engineRequests','rendererPreview')) {
        $old=$s.$flag; $s.$flag='false'; Reject { Assert-LoadMode $s LE3 $true }; $s.$flag=$old
    }
    $s.engineRequests=$true; Reject { Assert-LoadMode $s LE3 $true }
}

Case 'first-run settings appends are waited out before the freeze; any change during the load still refuses it' {
    $base = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\build-runner-tests'))
    $dir = Join-Path $base ([Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory (Join-Path $dir 'ASI') | Out-Null
    try {
        $ini = Join-Path $dir 'ASI\LE2MEVR.ini'; $exe = Join-Path $dir 'MassEffect2.exe'; $log = Join-Path $dir 'LE2MEVR.log'
        $prep = "[Debug]`r`nopenxrRuntime = C:\synthetic\steamxr_win64.json`r`n"
        [IO.File]::WriteAllText($ini, $prep); [IO.File]::WriteAllText($exe, 'synthetic exe'); [IO.File]::WriteAllText($log, '')
        $started = [DateTime]::UtcNow.AddSeconds(-1)
        # The mod's first tick during launch.ps1's wait: its blocks appended, then its markers.
        $polls = @{ n = 0 }
        $settled = Wait-RunModSettings $ini @($log) @{} $started {
            $polls.n++
            if ($polls.n -eq 1) { [IO.File]::AppendAllText($ini, "[Controls]`r`nsupportZone = capsule`r`n[Reload]`r`nenabled = 0`r`n") }
            if ($polls.n -eq 2) { [IO.File]::AppendAllText($log, "hands: calibration pitch 90.0`r`ncolour: profile auto`r`npower wheel: settings: X opens it`r`n") }
        } -TimeoutSeconds 10 -QuietMilliseconds 400 -PollMilliseconds 50
        Check ($settled.settled -and [IO.File]::ReadAllText($ini).StartsWith($prep + '[Controls]'))
        # load.ps1 freezes after that: an unchanged run passes.
        $identity = @(Get-LoadArtifactIdentity @($exe, $ini))
        Check ($identity.Count -eq 2 -and (Test-LoadArtifactsUnchanged $identity))
        $complete = [IO.File]::ReadAllText($ini)
        # During the load: a pure append (another block), an edit of a key, the same length rewritten, another
        # artifact changed: each one refuses the load.
        foreach ($change in @(
            { [IO.File]::AppendAllText($ini, "[Cover]`r`nprotect = 1`r`n") },
            { [IO.File]::WriteAllText($ini, $complete.Replace('enabled = 0', 'enabled = 1')) },
            { [IO.File]::WriteAllText($ini, $complete.Replace('capsule', 'CAPSULE')) },
            { [IO.File]::WriteAllText($exe, 'other exe') })) {
            & $change
            Check (-not (Test-LoadArtifactsUnchanged $identity))
            # The refusal names the changed file: the ini for the first three, the exe for the last.
            $named = @(Get-LoadArtifactChanges $identity)
            Check ($named.Count -eq 1 -and ($named[0].path -eq $ini -or $named[0].path -eq $exe) -and
                (Format-LoadArtifactChange $named[0]) -match '^\S+ [0-9A-F]{8} -> [0-9A-F]{8}$')
            [IO.File]::WriteAllText($ini, $complete); [IO.File]::WriteAllText($exe, 'synthetic exe')
            Check (Test-LoadArtifactsUnchanged $identity)
        }
        Reject { Test-LoadArtifactsUnchanged @() }
    } finally {
        $resolved = [IO.Path]::GetFullPath($dir)
        if (-not $resolved.StartsWith($base + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Unsafe test cleanup path' }
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}

"$count load tests passed"

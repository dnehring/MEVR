# SPDX-License-Identifier: MIT
# Offline synthetic safety tests. Never launches, deploys, touches game saves, or changes VR settings.
$ErrorActionPreference = 'Stop'
# CTest may inherit PowerShell 7's PSModulePath while executing Windows PowerShell 5.
# Import this process's built-in module explicitly; never change machine/user module paths.
Import-Module "$PSHOME\Modules\Microsoft.PowerShell.Management\Microsoft.PowerShell.Management.psd1" -ErrorAction Stop
Import-Module "$PSHOME\Modules\Microsoft.PowerShell.Utility\Microsoft.PowerShell.Utility.psd1" -ErrorAction Stop
. "$PSScriptRoot\session-common.ps1"
. "$PSScriptRoot\me3-crossings-common.ps1"
. "$PSScriptRoot\hitbox-ab-common.ps1"
$count = 0
function Check([bool]$Value) { if (-not $Value) { throw 'Assertion failed' } }
function Reject([scriptblock]$Action) { try { & $Action | Out-Null } catch { return }; throw "Expected refusal: $Action" }
function Case([string]$Name, [scriptblock]$Action) { & $Action; $script:count++; "PASS $Name" }
function With-ProcessObservations([object[]]$Sequence, [scriptblock]$Action) {
    $observations = New-Object Collections.Queue
    foreach ($entry in $Sequence) { $observations.Enqueue($entry) }
    function Get-Process {
        param([int]$Id, $ErrorAction)
        if ($Id -ne 42 -or -not $observations.Count) { throw 'Unexpected process lookup in synthetic test' }
        $observations.Dequeue()
    }
    & $Action
    Check ($observations.Count -eq 0)
}
$base = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\build-runner-tests'))
$root = Join-Path $base ([Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $root | Out-Null
try {
    Case 'each launch keeps its own logs, only those written since its request' {
        $session = Join-Path $root 'launch-logs-session'
        $logs = Join-Path $root 'launch-logs-game'
        New-Item -ItemType Directory -Force $session, (Join-Path $logs 'Logs'), (Join-Path $logs 'MELE2VR') | Out-Null
        $open = [pscustomobject]@{ session = $session }
        Check (@(Save-RunLaunchLogs $open @((Join-Path $logs 'Logs\LE2MEVR.log'))).Count -eq 0)   # no launch yet
        $request = [DateTime]::UtcNow.AddMinutes(-5)
        $open | Add-Member -NotePropertyName launchRequestedUtc -NotePropertyValue $request.ToString('o')
        $fresh = Join-Path $logs 'Logs\LE2MEVR.log'; [IO.File]::WriteAllText($fresh, 'this launch')
        $renderer = Join-Path $logs 'MELE2VR\MELE2VR_Log.txt'; [IO.File]::WriteAllText($renderer, 'renderer')
        $stale = Join-Path $logs 'Logs\old.log'; [IO.File]::WriteAllText($stale, 'before the launch')
        (Get-Item -LiteralPath $stale).LastWriteTimeUtc = $request.AddMinutes(-1)
        $kept = @(Save-RunLaunchLogs $open @($fresh, $renderer, $stale, (Join-Path $logs 'missing.log'), ''))
        $folder = Join-Path $session ('logs\launch-' + $request.ToString('yyyyMMdd-HHmmss', [Globalization.CultureInfo]::InvariantCulture))
        Check ($kept.Count -eq 2)
        Check ([IO.File]::ReadAllText((Join-Path $folder 'Logs-LE2MEVR.log')) -eq 'this launch')
        Check ([IO.File]::ReadAllText((Join-Path $folder 'MELE2VR-MELE2VR_Log.txt')) -eq 'renderer')
        Check (-not (Test-Path -LiteralPath (Join-Path $folder 'Logs-old.log')))
        [IO.File]::WriteAllText($fresh, 'this launch, later')    # again (a retried launch): the same copy, overwritten
        Check (@(Save-RunLaunchLogs $open @($fresh)).Count -eq 1)
        Check ([IO.File]::ReadAllText((Join-Path $folder 'Logs-LE2MEVR.log')) -eq 'this launch, later')
        Check (@(Get-RunCrashFiles).Count -eq 6)
    }
    Case 'live host log permits shared reader without closing writer' {
        $logPath = Join-Path $root 'live-host.log'
        $writer = [IO.File]::Open($logPath, [IO.FileMode]::Create, [IO.FileAccess]::Write, [IO.FileShare]::Read)
        try {
            $bytes = [Text.Encoding]::UTF8.GetBytes('dump-only: code dump attempted; renderer and hooks disabled')
            $writer.Write($bytes, 0, $bytes.Length); $writer.Flush()
            Reject { [IO.File]::ReadAllText($logPath) }
            Check ((Read-RunLog $logPath) -eq [Text.Encoding]::UTF8.GetString($bytes))
        } finally { $writer.Dispose() }
    }
    Case 'startup settings wait for writer but reject persistent locks and missing files' {
        $iniPath = Join-Path $root 'startup.ini'
        [IO.File]::WriteAllText($iniPath, 'complete settings')
        $script:startupWriter = [IO.File]::Open($iniPath, [IO.FileMode]::Open, [IO.FileAccess]::Write, [IO.FileShare]::None)
        try {
            Reject { Read-RunStartupText $iniPath 1 }
            $script:startupRetries = 0
            function Start-Sleep([int]$Milliseconds) {
                Check ($Milliseconds -eq 100)
                $script:startupRetries++
                $script:startupWriter.Dispose()
            }
            Check ((Read-RunStartupText $iniPath 2) -ceq 'complete settings')
            Check ($script:startupRetries -eq 1)
            Reject { Read-RunStartupText (Join-Path $root 'missing.ini') 2 }
            Check ($script:startupRetries -eq 1)
        } finally { $script:startupWriter.Dispose() }
    }
    Case 'scripts parse in Windows PowerShell' {
        foreach ($name in @('session-common', 'run-lock', 'prep', 'launch', 'restore', 'load', 'load-common', '..\vr-game-settings')) {
            $tokens = $null; $errors = $null
            [Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot "$name.ps1"), [ref]$tokens, [ref]$errors) | Out-Null
            Check (-not $errors)
        }
    }
    Case 'game-specific names and current files' {
        $a = Get-RunNames LE2; $b = Get-RunNames LE3
        Check ($a.process -eq 'MassEffect2' -and $b.process -eq 'MassEffect3' -and $a.current -ne $b.current)
        Reject { Get-RunNames LE1 }
    }
    Case 'valid modes and false switch rejection' {
        Assert-RunMode LE2 $false; Assert-RunMode LE3 $true
        Reject { Assert-RunMode LE3 $false }; Reject { Assert-RunMode LE2 $true }
        foreach ($script in @('prep', 'launch', 'restore')) {
            Reject { & "$PSScriptRoot\$script.ps1" -Holder synthetic -Game LE3 -DesktopDump:$false }
        }
    }
    Case 'the real headset is its own mode on either game (the headset tour)' {
        Assert-RunMode LE2 $false $false $false $false $true; Assert-RunMode LE3 $false $false $false $false $true
        Reject { Assert-RunMode LE3 $true $false $false $false $true }; Reject { Assert-RunMode LE3 $false $false $false $true $true }
        $real = [pscustomobject]@{ holder = 'owner'; game = 'LE3'; desktopDump = $false; engineProbe = $false; engineRequests = $false;
            rendererPreview = $false; realHeadset = $true }
        Assert-RunSession $real owner LE3 $false $false $false $false $true
        Reject { Assert-RunSession $real owner LE3 $false $false $false $true }   # a preview's commands on it
        Reject { Assert-RunSession $real owner LE3 $true $true $true }            # a dump's
        $real.game = 'LE2'
        Reject { Assert-RunSession $real owner LE2 $false }                       # the fake headset's own commands
        $real.realHeadset = 'true'
        Reject { Assert-RunSession $real owner LE2 $false $false $false $false $true }
        $legacy = [pscustomobject]@{ holder = 'owner' }
        Reject { Assert-RunSession $legacy owner LE2 $false $false $false $false $true }   # an older stretch isn't one
        Reject { & "$PSScriptRoot\prep.ps1" -Holder synthetic -Game LE2 -RealHeadset -SubmitDepth }
    }
    Case 'legacy LE2 ownership only' {
        $legacy = [pscustomobject]@{ holder = 'owner' }
        Assert-RunSession $legacy owner LE2 $false
        Reject { Assert-RunSession $legacy intruder LE2 $false }
        Reject { Assert-RunSession $legacy owner LE3 $true }
    }
    Case 'engine probe is explicit and cannot change an open mode' {
        Assert-RunMode LE3 $true $true
        Reject { Assert-RunMode LE2 $false $true }
        $session = [pscustomobject]@{ holder = 'owner'; game = 'LE3'; desktopDump = $true; engineProbe = $true }
        Assert-RunSession $session owner LE3 $true $true
        Reject { Assert-RunSession $session owner LE3 $true $false }
        $session.engineProbe = 'true'
        Reject { Assert-RunSession $session owner LE3 $true $true }
        Assert-RunDesktopConfig "[Debug]`nengineProbe = 1" $true
        Assert-RunDesktopConfig "[Debug]`ndumpOnly = 1" $false
        Reject { Assert-RunDesktopConfig "[Debug]`ndumpOnly = 1" $true }
        Reject { Assert-RunDesktopConfig "[Debug]`nengineProbe = 1`ndumpOnly = 1" $true }
    }
    Case 'reflection acceptance needs fresh consistent rows and no mismatches' {
        $path = Join-Path $root 'reflect.json'
        $began = [DateTime]::UtcNow.AddSeconds(-5)
        $validReport = '{"checks":2,"agree":1,"mismatches":0,"notReflected":1,"rows":[{"agree":true,"notReflected":false},{"agree":false,"notReflected":true}]}'
        [IO.File]::WriteAllText($path, $validReport)
        $receipt = Confirm-RunReflection $path $began
        Check ($receipt.agree -eq 1 -and $receipt.notReflected -eq 1)
        Reject { Confirm-RunReflection $path ([DateTime]::UtcNow.AddMinutes(1)) }
        [IO.File]::WriteAllText($path, $validReport.Replace('"agree":1', '"agree":2'))
        Reject { Confirm-RunReflection $path $began }
        [IO.File]::WriteAllText($path, $validReport.Replace('"mismatches":0', '"mismatches":1').Replace('"notReflected":1', '"notReflected":0').Replace('"notReflected":true', '"notReflected":false'))
        Reject { Confirm-RunReflection $path $began }
        [IO.File]::WriteAllText($path, '{}')
        Reject { Confirm-RunReflection $path $began }
    }
    Case 'request consumer needs explicit owned engine-request mode' {
        Assert-RunMode LE3 $true $true $true
        Reject { Assert-RunMode LE3 $true $false $true }
        $session = [pscustomobject]@{ holder = 'owner'; game = 'LE3'; desktopDump = $true; engineProbe = $true; engineRequests = $true }
        Assert-RunSession $session owner LE3 $true $true $true
        Reject { Assert-RunSession $session owner LE3 $true $true $false }
        $session.engineRequests = 'true'
        Reject { Assert-RunSession $session owner LE3 $true $true $true }
        Assert-RunDesktopConfig "[Debug]`nengineProbe = 1`nengineProbeRequests = 1" $true $true
        Reject { Assert-RunDesktopConfig "[Debug]`nengineProbe = 1" $true $true }
        Reject { Assert-RunDesktopConfig "[Debug]`nengineProbe = 1`nengineProbeRequests = 1" $true $false }
    }
    Case 'stale console requests are preserved and restored across redeploy' {
        $channel = Join-Path $root 'channel'; $sessionDir = Join-Path $root 'session'
        New-Item -ItemType Directory -Path $channel, $sessionDir | Out-Null
        [IO.File]::WriteAllText((Join-Path $channel 'console.request'), 'original request')
        $session = [pscustomobject]@{ session = $sessionDir }
        $currentFile = Join-Path $root 'current.json'
        Backup-RunConsole $session $currentFile $channel
        Check (-not (Test-Path -LiteralPath (Join-Path $channel 'console.request')))
        $session = Get-Content -LiteralPath $currentFile -Raw | ConvertFrom-Json
        [IO.File]::WriteAllText((Join-Path $channel 'console.request'), 'later request')
        [IO.File]::WriteAllText((Join-Path $channel 'console.result'), 'later result')
        Backup-RunConsole $session $currentFile $channel
        Restore-RunConsole $session $channel
        Check ([IO.File]::ReadAllText((Join-Path $channel 'console.request')) -eq 'original request')
        Check (-not (Test-Path -LiteralPath (Join-Path $channel 'console.result')))
        [IO.File]::WriteAllText((Join-Path $sessionDir 'console-before\console.request'), 'corrupt backup')
        Reject { Restore-RunConsole $session $channel }
        Check ([IO.File]::ReadAllText((Join-Path $channel 'console.request')) -eq 'original request')
    }
    Case 'explicit wrong game and malformed false strings rejected' {
        $session = [pscustomobject]@{ holder = 'owner'; game = 'LE3'; desktopDump = $true }
        Assert-RunSession $session owner LE3 $true
        Reject { Assert-RunSession $session owner LE2 $false }
        $session.desktopDump = 'false'
        Reject { Assert-RunSession $session owner LE3 $true }
    }
    Case 'paths reject escapes and retain legacy manifest relatives' {
        Check ((Resolve-RunChild $root '\child') -eq "$root\child")
        Check ((Resolve-RunChild $root "$root\child") -eq "$root\child")
        Reject { Resolve-RunChild $root '..\escape' }
        Reject { Resolve-RunChild $root $base }
        Reject { Resolve-RunChild $root ($root + '-sibling\x') }
    }
    Case 'PID path and creation time all required' {
        $p = [pscustomobject]@{ Id = 42; Path = 'C:\test\MassEffect3.exe'; StartTime = [DateTime]::UtcNow }
        $record = Get-RunProcessIdentity $p
        Assert-RunProcess $p $record $p.Path
        # As a session file gives it back, under either PowerShell (7.5+ reads the time as a DateTime).
        $read = $record | ConvertTo-Json | ConvertFrom-Json
        Assert-RunProcess $p $read $p.Path
        Assert-RunProcessForStop $p $read $p.Path
        $late = [pscustomobject]@{ Id = $p.Id; Path = $p.Path; StartTime = $p.StartTime.AddTicks(1) }
        Reject { Assert-RunProcess $late $read $p.Path }
        Reject { Assert-RunProcessForStop $late $read $p.Path }
        Reject { Assert-RunProcess $p ([pscustomobject]@{ pid = 42; path = $p.Path; startedUtc = $null }) $p.Path }
        Reject { Assert-RunProcess $p $null $p.Path }
        Reject { Assert-RunProcess $p $record 'C:\test\MassEffect2.exe' }
        $p.Id = 43; Reject { Assert-RunProcess $p $record $p.Path }; $p.Id = 42
        $p.StartTime = $p.StartTime.AddSeconds(1); Reject { Assert-RunProcess $p $record $p.Path }
    }
    $requested = [DateTime]::UtcNow
    $expected = 'C:\synthetic\MassEffectLauncher.exe'
    $liveProcess = [pscustomobject]@{ Id = 42; Path = $expected; StartTime = $requested.AddSeconds(1); HasExited = $false }
    $unreadableProcess = [pscustomobject]@{ Id = 42; Path = $null; StartTime = $null; HasExited = $false }
    Case 'launcher disappearing before or during identity read is skipped' {
        With-ProcessObservations @($null) { Check ($null -eq (Get-RunLaunchIdentity 42 $expected $requested)) }
        With-ProcessObservations @($unreadableProcess, $null) { Check ($null -eq (Get-RunLaunchIdentity 42 $expected $requested)) }
        $exited = [pscustomobject]@{ Id = 42; Path = $null; StartTime = $null; HasExited = $true }
        With-ProcessObservations @($liveProcess, $exited) { Check ($null -eq (Get-RunLaunchIdentity 42 $expected $requested)) }
    }
    Case 'live launcher must have the expected path and launch creation time' {
        With-ProcessObservations @($unreadableProcess, $liveProcess) {
            Check ($null -eq (Get-RunLaunchIdentity 42 $expected $requested)) # pending, never adopted from one sample
        }
        $partialWrong = [pscustomobject]@{ Id=42; Path='C:\other\launcher.exe'; StartTime=$null; HasExited=$false }
        With-ProcessObservations @($partialWrong, $liveProcess) { Reject { Get-RunLaunchIdentity 42 $expected $requested } }
        With-ProcessObservations @($liveProcess, $liveProcess) {
            $identity = Get-RunLaunchIdentity 42 $expected $requested
            Check ($identity.pid -eq 42 -and $identity.path -eq $expected -and $identity.startedUtc -eq $liveProcess.StartTime.ToString('o'))
        }
        $wrong = [pscustomobject]@{ Id = 42; Path = 'C:\other\launcher.exe'; StartTime = $requested; HasExited = $false }
        With-ProcessObservations @($wrong, $wrong) {
            $message = ''
            try { Get-RunLaunchIdentity 42 $expected $requested } catch { $message = $_.Exception.Message }
            Check ($message -like '*Unexpected live process*pid=42*' -and $message.Contains($wrong.Path) -and $message.Contains('startedUtc='))
        }
        $older = [pscustomobject]@{ Id = 42; Path = $expected; StartTime = $requested.AddMinutes(-1); HasExited = $false }
        With-ProcessObservations @($older, $older) { Reject { Get-RunLaunchIdentity 42 $expected $requested } }
    }
    Case 'unreadable live identity or PID replacement remains fail closed' {
        With-ProcessObservations @($unreadableProcess, $unreadableProcess) { Reject { Get-RunLaunchIdentity 42 $expected $requested } }
        $replacement = [pscustomobject]@{ Id = 42; Path = $expected; StartTime = $requested.AddSeconds(2); HasExited = $false }
        With-ProcessObservations @($liveProcess, $replacement) { Reject { Get-RunLaunchIdentity 42 $expected $requested } }
    }
    # Launch adoption over time (Step-RunAdoption): synthetic observations only, no process is started or stopped.
    $gameExe = 'C:\synthetic\MassEffect2.exe'
    function Obs([int]$ProcessId, $Path, $Start, [switch]$Gone) {
        if ($Gone) { return [pscustomobject]@{ pid = $ProcessId; alive = $false; readable = $false; changed = $false; path = $null; startedUtc = $null } }
        [pscustomobject]@{ pid = $ProcessId; alive = $true; readable = [bool]($Path -and $null -ne $Start); changed = $false; path = $Path; startedUtc = $Start }
    }
    Case 'launch adoption waits out a suspended launcher, then records it' {
        $a = New-RunAdoption 'MassEffectLauncher' $expected $requested
        $born = $requested.AddSeconds(1)
        foreach ($s in 0..13) { Check ($null -eq (Step-RunAdoption $a @(Obs 7 $null $born) $requested.AddSeconds(1 + $s))) }
        $identity = Step-RunAdoption $a @(Obs 7 $expected $born) $requested.AddSeconds(15)
        Check ($identity.pid -eq 7 -and $identity.path -eq $expected -and $identity.startedUtc -eq $born.ToString('o'))
        $p = [pscustomobject]@{ Id = 7; Path = $expected; StartTime = $born }
        Assert-RunProcess $p $identity $expected # the same record -Stop, load.ps1 and restore.ps1 already accept
        Check ((@(Get-RunAdoptionLines $a) -join "`n") -match 'not readable yet(?s).*readable after 14 s unreadable(?s).*adopted pid=7')
        Check (@(Get-RunAdoptionLines $a).Count -eq 0) # each line handed out once
        Check ($null -eq (Step-RunAdoption $a @() $requested.AddSeconds(17))) # the launcher ends after starting the game
        Check ((@(Get-RunAdoptionLines $a) -join "`n") -match 'pid=7 exited .*recorded earlier')
    }
    Case 'launch adoption drops a candidate that exits and adopts the survivor after the settle time' {
        $a = New-RunAdoption 'MassEffect2' $gameExe $requested -SettleSeconds 5
        $first = $requested.AddSeconds(2); $second = $requested.AddSeconds(17)
        Check ($null -eq (Step-RunAdoption $a @(Obs 11 $gameExe $first) $requested.AddSeconds(2)))
        Check ($null -eq (Step-RunAdoption $a @(Obs 11 $gameExe $first) $requested.AddSeconds(4))) # readable, not settled
        Check ($null -eq (Step-RunAdoption $a @(Obs 11 -Gone) $requested.AddSeconds(5)))
        Check ($null -eq (Step-RunAdoption $a @() $requested.AddSeconds(10)))
        Check ($null -eq (Step-RunAdoption $a @(Obs 12 $null $second) $requested.AddSeconds(17))) # successor, still suspended
        foreach ($s in 18..22) { Check ($null -eq (Step-RunAdoption $a @(Obs 12 $gameExe $second) $requested.AddSeconds($s))) }
        $identity = Step-RunAdoption $a @(Obs 12 $gameExe $second) $requested.AddSeconds(23)
        Check ($identity.pid -eq 12 -and $identity.startedUtc -eq $second.ToString('o'))
        $text = @(Get-RunAdoptionLines $a) -join "`n"
        Check ($text -match 'pid=11 exited' -and $text -match 'candidate seen: pid=12' -and $text -match 'adopted pid=12')
        Check ($text -notmatch 'adopted pid=11')
    }
    Case 'launch adoption restarts the settle time when an identity stops reading and refuses persistent unreadability' {
        $a = New-RunAdoption 'MassEffect2' $gameExe $requested -SettleSeconds 5
        $born = $requested.AddSeconds(1)
        Check ($null -eq (Step-RunAdoption $a @(Obs 21 $gameExe $born) $requested.AddSeconds(1)))
        Check ($null -eq (Step-RunAdoption $a @(Obs 21 $null $born) $requested.AddSeconds(4))) # exiting or briefly unreadable
        Check ($null -eq (Step-RunAdoption $a @(Obs 21 $gameExe $born) $requested.AddSeconds(7)))
        Check ($null -eq (Step-RunAdoption $a @(Obs 21 $gameExe $born) $requested.AddSeconds(11))) # 4 s since it read again
        Check ($null -ne (Step-RunAdoption $a @(Obs 21 $gameExe $born) $requested.AddSeconds(12)))
        $b = New-RunAdoption 'MassEffect2' $gameExe $requested -SettleSeconds 5
        Check ($null -eq (Step-RunAdoption $b @(Obs 22 $null $born) $requested.AddSeconds(1)))
        Check ($null -eq (Step-RunAdoption $b @(Obs 22 $null $born) $requested.AddSeconds(61)))
        Reject { Step-RunAdoption $b @(Obs 22 $null $born) $requested.AddSeconds(62) }
    }
    Case 'launch adoption refuses two live candidates, earlier or foreign processes and replaced identities' {
        $born = $requested.AddSeconds(1)
        $a = New-RunAdoption 'MassEffect2' $gameExe $requested -SettleSeconds 5
        Reject { Step-RunAdoption $a @((Obs 31 $gameExe $born), (Obs 32 $null $born)) $requested.AddSeconds(2) }
        foreach ($bad in @((Obs 33 $gameExe $requested.AddMinutes(-1)), (Obs 33 $null $requested.AddMinutes(-1)),
            (Obs 33 'C:\other\MassEffect2.exe' $born), (Obs 33 'C:\other\MassEffect2.exe' $null))) {
            $a = New-RunAdoption 'MassEffect2' $gameExe $requested -SettleSeconds 5
            Reject { Step-RunAdoption $a @($bad) $requested.AddSeconds(2) }
        }
        $a = New-RunAdoption 'MassEffect2' $gameExe $requested -SettleSeconds 5
        $changed = Obs 34 $gameExe $born; $changed.changed = $true; $changed.readable = $false
        Reject { Step-RunAdoption $a @($changed) $requested.AddSeconds(2) }
        $a = New-RunAdoption 'MassEffect2' $gameExe $requested -SettleSeconds 5
        Check ($null -eq (Step-RunAdoption $a @(Obs 35 $gameExe $born) $requested.AddSeconds(2)))
        Reject { Step-RunAdoption $a @(Obs 35 $gameExe $born.AddSeconds(3)) $requested.AddSeconds(4) } # PID replaced
        $a = New-RunAdoption 'MassEffect2' $gameExe $requested -SettleSeconds 5
        Check ($null -eq (Step-RunAdoption $a @(Obs 36 -Gone) $requested.AddSeconds(2)))
        Reject { Step-RunAdoption $a @(Obs 36 $gameExe $born) $requested.AddSeconds(3) } # alive again after it exited
        $foreign = @([pscustomobject]@{ pid = 37; startedUtc = $born.ToString('o'); source = 'le3-current.json' })
        $a = New-RunAdoption 'MassEffect2' $gameExe $requested -SettleSeconds 5
        Reject { Step-RunAdoption $a @(Obs 37 $gameExe $born) $requested.AddSeconds(2) $foreign }
        $a = New-RunAdoption 'MassEffect2' $gameExe $requested -SettleSeconds 5
        Reject { Step-RunAdoption $a @(Obs 37 $null $null) $requested.AddSeconds(2) $foreign }
        $a = New-RunAdoption 'MassEffect2' $gameExe $requested -SettleSeconds 0 # a stale foreign record of a reused PID
        Check ($null -ne (Step-RunAdoption $a @(Obs 37 $gameExe $born.AddSeconds(1)) $requested.AddSeconds(3) $foreign))
    }
    Case 'launch candidate reads tolerate suspension and exit but report replacement' {
        $born = $requested.AddSeconds(1)
        $suspended = [pscustomobject]@{ Id = 42; Path = $null; StartTime = $born; HasExited = $false }
        With-ProcessObservations @($suspended, $suspended) {
            $o = Read-RunCandidate 42; Check ($o.alive -and -not $o.readable -and -not $o.changed -and $o.startedUtc -eq $born)
        }
        With-ProcessObservations @($null) { Check (-not (Read-RunCandidate 42).alive) }
        $exited = [pscustomobject]@{ Id = 42; Path = $null; StartTime = $null; HasExited = $true }
        With-ProcessObservations @($liveProcess, $exited) { Check (-not (Read-RunCandidate 42).alive) }
        With-ProcessObservations @($liveProcess, $liveProcess) {
            $o = Read-RunCandidate 42; Check ($o.readable -and $o.path -eq $expected -and $o.startedUtc -eq $liveProcess.StartTime)
        }
        $replacement = [pscustomobject]@{ Id = 42; Path = $expected; StartTime = $requested.AddSeconds(2); HasExited = $false }
        With-ProcessObservations @($liveProcess, $replacement) { $o = Read-RunCandidate 42; Check ($o.changed -and -not $o.readable) }
        $denied = [pscustomobject]@{ Id = 42; Path = $null; StartTime = $born } | Add-Member -MemberType ScriptProperty -Name HasExited -Value { throw 'Access is denied' } -PassThru
        With-ProcessObservations @($denied, $denied) { $o = Read-RunCandidate 42; Check ($o.alive -and -not $o.readable) }
    }
    Case 'foreign process records come only from other open sessions' {
        $oldData = $env:LOCALAPPDATA
        $env:LOCALAPPDATA = Join-Path $root 'foreign-appdata'
        try {
            $sessions = Join-Path $env:LOCALAPPDATA 'MEVR\sessions'; New-Item -ItemType Directory -Force $sessions | Out-Null
            $own = Join-Path $sessions 'le2-current.json'
            '{"gameProcess":{"pid":5,"path":"x","startedUtc":"a"}}' | Set-Content -LiteralPath $own
            '{"gameProcess":{"pid":6,"path":"y","startedUtc":"b"},"launcherProcess":null}' | Set-Content -LiteralPath (Join-Path $sessions 'le3-current.json')
            'not json' | Set-Content -LiteralPath (Join-Path $sessions 'broken-current.json')
            $rows = @(Get-RunForeignProcesses $own)
            Check ($rows.Count -eq 1 -and $rows[0].pid -eq 6 -and $rows[0].startedUtc -eq 'b' -and $rows[0].source -eq 'le3-current.json')
        } finally { $env:LOCALAPPDATA = $oldData }
    }
    Case 'the run lock''s cap: -Extend stops at the hard deadline, the watchdog ends an overrun run and releases it' {
        $oldData = $env:LOCALAPPDATA
        $env:LOCALAPPDATA = Join-Path $root 'watchdog-appdata'
        try {
            $mevr = Join-Path $env:LOCALAPPDATA 'MEVR'; New-Item -ItemType Directory -Force $mevr | Out-Null
            $lockFile = Join-Path $mevr 'game-run.lock'
            function Write-TestLock([double]$deadlineS, [double]$hardS) {
                $now = Get-Date
                $o = [pscustomobject]@{ holder = 'wt'; since = $now.AddMinutes(-2).ToString('s'); note = 'synthetic'
                    deadline = $now.AddSeconds($deadlineS).ToString('s'); hardDeadline = $now.AddSeconds($hardS).ToString('s'); extensions = 0
                    restore = "& 'C:\nowhere\restore.ps1' -Holder 'wt' -Game LE2" }
                [IO.File]::WriteAllText($lockFile, ($o | ConvertTo-Json), (New-Object Text.UTF8Encoding($false)))
            }
            Write-TestLock -1 600
            & powershell -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\run-lock.ps1" -Extend -Holder wt -Minutes 1 -NoWatchdog | Out-Null
            $l = Get-Content -LiteralPath $lockFile -Raw | ConvertFrom-Json
            Check ([datetime]$l.deadline -gt (Get-Date) -and [int]$l.extensions -eq 1)
            & powershell -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\run-lock.ps1" -Extend -Holder wt -Minutes 500 -NoWatchdog | Out-Null
            $l = Get-Content -LiteralPath $lockFile -Raw | ConvertFrom-Json
            Check ($l.deadline -eq $l.hardDeadline -and [int]$l.extensions -eq 2)
            & powershell -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\run-lock.ps1" -Extend -Holder wt -Minutes 1 -NoWatchdog | Out-Null
            $l = Get-Content -LiteralPath $lockFile -Raw | ConvertFrom-Json
            Check ($l.deadline -eq $l.hardDeadline)   # a shorter extension never shortens the cap
            Reject { & powershell -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\run-lock.ps1" -Extend -Holder someone-else -NoWatchdog; if ($LASTEXITCODE) { throw 'refused' } }
            Write-TestLock -1 600
            & powershell -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\run-watchdog.ps1" -Holder wt -IntervalS 0.2 -Simulate | Out-Null
            $w = Get-Content -LiteralPath (Join-Path $mevr 'run-watchdog.json') -Raw | ConvertFrom-Json
            Check ($w.state -eq 'tripped' -and $w.why -like 'over the cap*' -and (@($w.actions) -join ';') -like '*would run the restore*')
            Check (-not (Test-Path -LiteralPath $lockFile))
        } finally { $env:LOCALAPPDATA = $oldData }
    }
    $live = Join-Path $root 'live'; $backup = Join-Path $root 'backup'; $manifest = Join-Path $root 'before.json'
    New-Item -ItemType Directory $live | Out-Null
    [IO.File]::WriteAllText("$live\save[1].pcsav", 'synthetic save bytes')
    Case 'backup verifies literal filenames and publishes complete manifest' {
        Backup-RunRoot $live $backup $manifest
        Assert-RunBackup $live $backup $manifest
        Check ((Get-FileHash -LiteralPath "$live\save[1].pcsav").Hash -eq (Get-FileHash -LiteralPath "$backup\save[1].pcsav").Hash)
    }
    Case 'incomplete or altered backup rejected before restore' {
        $original = [IO.File]::ReadAllText($manifest)
        [IO.File]::WriteAllText($manifest, '[]'); Reject { Assert-RunBackup $live $backup $manifest }
        [IO.File]::WriteAllText($manifest, $original)
        [IO.File]::WriteAllText("$backup\save[1].pcsav", 'changed'); Reject { Assert-RunBackup $live $backup $manifest }
        [IO.File]::WriteAllText("$backup\save[1].pcsav", 'synthetic save bytes')
    }
    Case 'failed robocopy never publishes backup manifest' {
        function robocopy { $global:LASTEXITCODE = 8 }
        try { Reject { Backup-RunRoot $live "$root\failed" "$root\failed.json" }; Check (-not (Test-Path "$root\failed.json")) }
        finally { Remove-Item Function:\robocopy }
    }
    Case 'empty source directory has a valid empty manifest' {
        New-Item -ItemType Directory "$root\empty" | Out-Null
        Backup-RunRoot "$root\empty" "$root\empty-backup" "$root\empty.json"
        Assert-RunBackup "$root\empty" "$root\empty-backup" "$root\empty.json"
    }
    $exe = Join-Path $root 'fake.exe'
    $bytes = New-Object byte[] 512
    [BitConverter]::GetBytes([uint16]0x5A4D).CopyTo($bytes, 0)
    [BitConverter]::GetBytes([int]64).CopyTo($bytes, 60)
    [BitConverter]::GetBytes([uint32]0x4550).CopyTo($bytes, 64)
    [BitConverter]::GetBytes([uint16]1).CopyTo($bytes, 70)
    [BitConverter]::GetBytes([uint32]0x12345678).CopyTo($bytes, 72)
    [BitConverter]::GetBytes([uint16]240).CopyTo($bytes, 84)
    [Text.Encoding]::ASCII.GetBytes('.text').CopyTo($bytes, 328)
    [BitConverter]::GetBytes([uint32]32).CopyTo($bytes, 336)
    [BitConverter]::GetBytes([uint32]4096).CopyTo($bytes, 340)
    [IO.File]::WriteAllBytes($exe, $bytes)
    $meta = Join-Path $root 'MassEffect-12345678.txt'
    $binary = Join-Path $root 'MassEffect-12345678.text.bin'
    $valid = "timestamp=0x12345678`ntext_rva=0x1000`ntext_size=0x20`npatched_starts=0`npatched=`n"
    [IO.File]::WriteAllText($meta, $valid)
    [IO.File]::WriteAllBytes($binary, (New-Object byte[] 32))
    Case 'dump receipt binds installed exe header and both artifact hashes' {
        $r = Confirm-RunDump $exe $root
        Check ($r.exeSha256 -eq (Get-FileHash $exe).Hash -and $r.binarySha256 -eq (Get-FileHash $binary).Hash -and $r.patchedStarts -eq 0)
    }
    Case 'wrong-build metadata and duplicate fields rejected' {
        [IO.File]::WriteAllText($meta, $valid.Replace('0x12345678', '0x11111111')); Reject { Confirm-RunDump $exe $root }
        [IO.File]::WriteAllText($meta, $valid + 'text_size=0x20'); Reject { Confirm-RunDump $exe $root }
        [IO.File]::WriteAllText($meta, $valid)
    }
    Case 'patch count and RVAs must agree with the selected text section' {
        [IO.File]::WriteAllText($meta, $valid.Replace('patched_starts=0', 'patched_starts=1')); Reject { Confirm-RunDump $exe $root }
        [IO.File]::WriteAllText($meta, $valid.Replace('patched_starts=0', 'patched_starts=1').Replace('patched=', 'patched=0x2000')); Reject { Confirm-RunDump $exe $root }
        [IO.File]::WriteAllText($meta, $valid)
    }
    Case 'truncated dump and malformed executable rejected' {
        [IO.File]::WriteAllBytes($binary, (New-Object byte[] 31)); Reject { Confirm-RunDump $exe $root }
        $bytes[0] = 0; [IO.File]::WriteAllBytes($exe, $bytes); Reject { Get-RunTextIdentity $exe }
    }
    Case 'old host cannot bypass dump-only guard' {
        [IO.File]::WriteAllText("$root\host.asi", 'old host'); Reject { Assert-RunDumpHost "$root\host.asi" }
        [IO.File]::WriteAllText("$root\host.asi", 'dump-only: code dump attempted; renderer and hooks disabled')
        Assert-RunDumpHost "$root\host.asi"
        Reject { Assert-RunDumpHost "$root\host.asi" $true }
        [IO.File]::WriteAllText("$root\host.asi", 'engine-probe: host renderer disabled')
        Assert-RunDumpHost "$root\host.asi" $true
        Reject { Assert-RunDumpHost "$root\host.asi" $false }
    }
    Case 'preview is explicit LE3-only mode and rejects mixed or false metadata' {
        Assert-RunMode LE3 $false $false $false $true
        foreach ($flags in @(@($true,$false,$false), @($false,$true,$false), @($false,$false,$true))) {
            Reject { Assert-RunMode LE3 $flags[0] $flags[1] $flags[2] $true }
        }
        Reject { Assert-RunMode LE2 $false $false $false $true }
        $session = [pscustomobject]@{holder='owner';game='LE3';desktopDump=$false;engineProbe=$false;engineRequests=$false;rendererPreview=$true}
        Assert-RunSession $session owner LE3 $false $false $false $true
        Reject { Assert-RunSession $session intruder LE3 $false $false $false $true }
        Reject { Assert-RunSession $session owner LE3 $true $true $true }
        foreach ($field in @('desktopDump','engineProbe','engineRequests','rendererPreview')) {
            $saved = $session.$field; $session.$field = 'false'
            Reject { Assert-RunSession $session owner LE3 $false $false $false $true }
            $session.$field = $saved
        }
        $session.PSObject.Properties.Remove('engineRequests')
        Reject { Assert-RunSession $session owner LE3 $false $false $false $true }
        foreach ($script in @('prep','launch','restore')) {
            Reject { & "$PSScriptRoot\$script.ps1" -Holder synthetic -Game LE3 -RendererPreview -DesktopDump }
        }
    }
    Case 'preview request quarantine preserves replay input bytes and original absence' {
        $channel = Join-Path $root 'preview-channel'; $sessionDir = Join-Path $root 'preview-channel-session'
        New-Item -ItemType Directory $channel,$sessionDir | Out-Null
        $request = Join-Path $channel 'replay.request'; $snapshot = Join-Path $channel 'snapshot.request'
        [IO.File]::WriteAllBytes($request, [byte[]]@(239,187,191,105,110,112,117,116,115,61,49,13,10))
        $hash = (Get-FileHash -LiteralPath $request).Hash
        [IO.File]::WriteAllText((Join-Path $channel 'unknown.request'), 'not ours')
        $session = [pscustomobject]@{session=$sessionDir}; $currentFile=Join-Path $root 'preview-channel-current.json'
        Backup-RunConsole $session $currentFile $channel -Names (Get-PreviewChannels) -Metadata previewChannelsBefore -Directory preview-channels-before
        Check (-not (Test-Path -LiteralPath $request))
        [IO.File]::WriteAllText($request,'a different replay with inputs'); [IO.File]::WriteAllText($snapshot,'capture')
        Backup-RunConsole $session $currentFile $channel -Names (Get-PreviewChannels) -Metadata previewChannelsBefore -Directory preview-channels-before
        Check (-not (Test-Path -LiteralPath $request))
        Restore-RunConsole $session $channel -Names (Get-PreviewChannels) -Metadata previewChannelsBefore -Directory preview-channels-before
        Check ((Get-FileHash -LiteralPath $request).Hash -eq $hash)
        Check (-not (Test-Path -LiteralPath $snapshot))
        Check ([IO.File]::ReadAllText((Join-Path $channel 'unknown.request')) -eq 'not ours')
    }
    Case 'preview exact environment restores bytes absence and rejects corrupt backup before mutation' {
        $envRoot=Join-Path $root 'environment'; $sessionDir=Join-Path $root 'env-session'
        New-Item -ItemType Directory $envRoot,$sessionDir | Out-Null
        $paths=[ordered]@{null=(Join-Path $envRoot 'null.json');steam=(Join-Path $envRoot 'steam.json');chaperone=(Join-Path $envRoot 'chap.json');le1=(Join-Path $envRoot 'le1.ini')}
        [IO.File]::WriteAllText($paths.null,'{"driver_null":{"enable":false}}')
        [IO.File]::WriteAllText($paths.steam,' { "custom" : 12 } ')
        [IO.File]::WriteAllText($paths.le1,"[Debug]`r`nopenxrRuntime = OriginalXR`r`n")
        $rows=@(Backup-PreviewEnvironment $sessionDir $paths)
        $session=[pscustomobject]@{session=$sessionDir;previewEnvironment=$rows}
        foreach ($path in $paths.Values) { [IO.File]::WriteAllText($path,'changed by fake session') }
        Restore-PreviewEnvironment $session $paths
        Check (-not (Test-Path -LiteralPath $paths.chaperone))
        Check ([IO.File]::ReadAllText($paths.steam) -ceq ' { "custom" : 12 } ')
        Check ([IO.File]::ReadAllText($paths.le1).Contains('OriginalXR'))
        $before=(Get-FileHash -LiteralPath $paths.null).Hash
        [IO.File]::WriteAllText((Join-Path $sessionDir 'preview-environment\steam'),'corrupt')
        Reject { Restore-PreviewEnvironment $session $paths }
        Check ((Get-FileHash -LiteralPath $paths.null).Hash -eq $before)
    }
    Case 'preview refuses an existing fake owner and running VR without changing files' {
        $envRoot=Join-Path $root 'idle-environment'; New-Item -ItemType Directory $envRoot | Out-Null
        $paths=[ordered]@{null=(Join-Path $envRoot 'null.json');steam=(Join-Path $envRoot 'steam.json')}
        [IO.File]::WriteAllText($paths.null,'{"driver_null":{"enable":false}}')
        [IO.File]::WriteAllText($paths.steam,'{"steamvr":{}}')
        $undo=Join-Path $envRoot 'undo.json'
        function Get-Process { param($Name,$ErrorAction); return $null }
        Assert-PreviewIdle $paths $undo
        [IO.File]::WriteAllText($undo,'{}'); Reject { Assert-PreviewIdle $paths $undo }; Remove-Item -LiteralPath $undo
        [IO.File]::WriteAllText($paths.steam,'{"steamvr":{"forcedDriver":"null"}}'); Reject { Assert-PreviewIdle $paths $undo }
        [IO.File]::WriteAllText($paths.steam,'{"steamvr":{}}')
        function Get-Process { param($Name,$ErrorAction); return [pscustomobject]@{Id=99} }
        Reject { Assert-PreviewIdle $paths $undo }
    }
    Case 'preview configuration and artifact hashes bind actual host and module' {
        Check ((Get-PreviewModConfig) -match '(?s)\[Pointer\]\s+setCursor\s*=\s*0')
        $bin=Join-Path $root 'preview-bin'; New-Item -ItemType Directory (Join-Path $bin 'ASI') | Out-Null
        [IO.File]::WriteAllText((Join-Path $bin 'ASI\LE3MEVR.ini'),(Get-PreviewModConfig))
        [IO.File]::WriteAllText((Join-Path $bin 'MELE3VR.ini'),(Get-PreviewRendererConfig))
        [IO.File]::WriteAllText((Join-Path $bin 'MassEffect3.exe'),'synthetic exe')
        [IO.File]::WriteAllText((Join-Path $bin 'ASI\LE3MEVR.asi'),'synthetic host')
        $module=Join-Path $bin 'module.dll'; [IO.File]::WriteAllText($module,'synthetic module')
        [IO.File]::WriteAllText((Join-Path $bin 'ASI\LE3MEVR.modpath'),$module)
        Assert-PreviewConfig $bin
        # research/80 section 13: prep's -SubmitDepth is part of the protected text, recorded with the stretch's options
        Check ((Get-PreviewModConfig $true) -ceq ((Get-PreviewModConfig) + "[Stereo]`r`nsubmitDepth = 1`r`n"))
        Check (-not ((Get-PreviewModConfig) -match 'submitDepth'))
        Reject { Assert-PreviewConfig $bin -SubmitDepth $true }
        Check (-not (Get-PreviewOptions ([pscustomobject]@{})).submitDepth)
        Check ((Get-PreviewOptions ([pscustomobject]@{ previewSubmitDepth = $true })).submitDepth)
        Reject { Get-PreviewOptions ([pscustomobject]@{ previewSubmitDepth = 'yes' }) }
        # research/78 section 8.1: prep's -PreviewAlternateFrameWarp joins submitDepth in one [Stereo] block of the protected text
        Check ((Get-PreviewModConfig $false '' 5) -ceq ((Get-PreviewModConfig) + "[Stereo]`r`nalternateFrameWarp = 5`r`n"))
        Check ((Get-PreviewModConfig $true '' 2) -ceq ((Get-PreviewModConfig) + "[Stereo]`r`nsubmitDepth = 1`r`nalternateFrameWarp = 2`r`n"))
        Reject { Get-PreviewModConfig $false '' 6 }
        Check ((Get-PreviewOptions ([pscustomobject]@{})).alternateFrameWarp -eq 0)
        Check ((Get-PreviewOptions ([pscustomobject]@{ previewAlternateFrameWarp = 5 })).alternateFrameWarp -eq 5)
        Reject { Get-PreviewOptions ([pscustomobject]@{ previewAlternateFrameWarp = 7 }) }
        Reject { Assert-PreviewConfig $bin -AlternateFrameWarp 5 }
        # research/78-afw 10.2: prep's -PreviewDlssSr joins the same [Stereo] block, after the hybrid's mode
        Check ((Get-PreviewModConfig $false '' 5 1) -ceq ((Get-PreviewModConfig) + "[Stereo]`r`nalternateFrameWarp = 5`r`ndlssSr = 1`r`n"))
        Check ((Get-PreviewModConfig $false '' 0 2) -ceq ((Get-PreviewModConfig) + "[Stereo]`r`ndlssSr = 2`r`n"))
        Reject { Get-PreviewModConfig $false '' 0 3 }
        Check ((Get-PreviewOptions ([pscustomobject]@{})).dlssSr -eq 0)
        Check ((Get-PreviewOptions ([pscustomobject]@{ previewDlssSr = 1 })).dlssSr -eq 1)
        Reject { Get-PreviewOptions ([pscustomobject]@{ previewDlssSr = 3 }) }
        Reject { Get-PreviewModConfig $false '0' 5 1 }
        $dlssText = (Get-PreviewModConfig $false '' 5 1) + "dlssBaseWidth=3072`r`ndlssBaseHeight=2216`r`n"
        Check ((@(Get-PreviewMissingDefaultSections $dlssText $false '' 5 1)).Count -gt 0)   # the base kept, defaults still to come
        Reject { Get-PreviewMissingDefaultSections ((Get-PreviewModConfig $false '' 5 1) + "dlssSr=2`r`n") $false '' 5 1 }
        Reject { Get-PreviewMissingDefaultSections $dlssText $false '' 5 0 }
        # prep's -PreviewHdrDisplay (lane STEREO2): the [Colour] block with hdrDisplay in the protected text, from the first frame
        Check ((Get-PreviewModConfig $false '0') -ceq ((Get-PreviewModConfig) + "[Colour]`r`nhdrDisplay = 0`r`nprofile=auto`r`ncompare=0`r`ndither=0.5`r`n"))
        Check ((Get-PreviewModConfig $true '-1').EndsWith("submitDepth = 1`r`n[Colour]`r`nhdrDisplay = -1`r`nprofile=auto`r`ncompare=0`r`ndither=0.5`r`n"))
        Check (-not ((Get-PreviewModConfig) -match 'hdrDisplay'))
        Reject { Get-PreviewModConfig $false '1' }
        Reject { Assert-PreviewConfig $bin -HdrDisplay '0' }
        Check ((Get-PreviewOptions ([pscustomobject]@{})).hdrDisplay -ceq '')
        Check ((Get-PreviewOptions ([pscustomobject]@{ previewHdrDisplay = '0' })).hdrDisplay -ceq '0')
        Reject { Get-PreviewOptions ([pscustomobject]@{ previewHdrDisplay = 0 }) }
        Reject { Get-PreviewOptions ([pscustomobject]@{ previewHdrDisplay = '1' }) }
        # With the block protected, Colour is never awaited as an appended block (it writes none: profile is there).
        $all = @('Controls','Holsters','Squad','Throwables','Comfort','Sights','Interact','Vent','Hud','Mako','Cockpit','Galaxy',
            'WorldUi','Game','SquadContext','SquadOrders','Voice','PowerWheel','Cover','Reload','Hair') | ForEach-Object { "[$_]`r`nenabled=1`r`n" }
        Check (@(Get-PreviewMissingDefaultSections ((Get-PreviewModConfig $false '0') + ($all -join '')) $false '0').Count -eq 0)
        Check ((@(Get-PreviewMissingDefaultSections ((Get-PreviewModConfig) + ($all -join '')) $false '') -join ',') -ceq 'Colour')
        $artifacts=@(Get-PreviewArtifacts $bin); Check ($artifacts.Count -eq 6); Assert-RunArtifacts $artifacts
        [IO.File]::WriteAllText($module,'new module'); Reject { Assert-RunArtifacts $artifacts }
        [IO.File]::AppendAllText((Join-Path $bin 'ASI\LE3MEVR.ini'),"`r`nengineProbe=1")
        Reject { Assert-PreviewConfig $bin }
        Check ((Get-RunRendererLog LE3).EndsWith('MELEVR\ME3PassiveDxgiProbe.log'))
    }
    Case 'preview startup accepts recorded defaults but refuses protected overrides and binary drift' {
        $bin=Join-Path $root 'preview-defaults'; New-Item -ItemType Directory (Join-Path $bin 'ASI') | Out-Null
        $mod=Join-Path $bin 'ASI\LE3MEVR.ini'; $renderer=Join-Path $bin 'MELE3VR.ini'
        $dll=Join-Path $bin 'module.dll'; [IO.File]::WriteAllText($dll,'synthetic module')
        [IO.File]::WriteAllText($mod,(Get-PreviewModConfig)); [IO.File]::WriteAllText($renderer,(Get-PreviewRendererConfig))
        $artifacts=@($mod,$renderer,$dll | ForEach-Object { [pscustomobject]@{path=$_;sha256=(Get-FileHash $_).Hash} })
        Check (-not (Confirm-PreviewInitializedConfig $bin $artifacts).defaultsAppended)
        $valid=(Get-PreviewModConfig)+"[Colour]`r`nprofile=auto`r`n[Controls]`r`nsupportGrip=1`r`n"
        [IO.File]::WriteAllText($mod,$valid)
        Check ((Confirm-PreviewInitializedConfig $bin $artifacts).defaultsAppended)
        Reject { Assert-PreviewConfig $bin } # prelaunch remains exact
        foreach ($bad in @("[Debug]`nrequests=0", "[Pointer]`nsetCursor=1", "[Unknown]`nx=1", "x=1", "[Colour]`nx=1`nx=2", "[Colour]`nx=1`n[Colour]`ny=2")) {
            [IO.File]::WriteAllText($mod,((Get-PreviewModConfig)+$bad))
            Reject { Confirm-PreviewInitializedConfig $bin $artifacts }
        }
        [IO.File]::WriteAllText($mod,$valid.Replace('requests = 1','requests = 0'))
        Reject { Confirm-PreviewInitializedConfig $bin $artifacts }
        [IO.File]::WriteAllText($mod,$valid); [IO.File]::WriteAllText($renderer,(Get-PreviewRendererConfig 2))
        Reject { Confirm-PreviewInitializedConfig $bin $artifacts }
        [IO.File]::WriteAllText($renderer,(Get-PreviewRendererConfig)); [IO.File]::WriteAllText($dll,'changed module')
        Reject { Confirm-PreviewInitializedConfig $bin $artifacts }
    }
    Case 'preview readiness waits for complete defaults and fresh writer completion before freezing' {
        $bin=Join-Path $root 'preview-ready'; New-Item -ItemType Directory (Join-Path $bin 'ASI') | Out-Null
        $mod=Join-Path $bin 'ASI\LE3MEVR.ini'; $renderer=Join-Path $bin 'MELE3VR.ini'
        $dll=Join-Path $bin 'module.dll'; $log=Join-Path $bin 'startup.log'
        [IO.File]::WriteAllText($mod,(Get-PreviewModConfig)); [IO.File]::WriteAllText($renderer,(Get-PreviewRendererConfig))
        [IO.File]::WriteAllText($dll,'synthetic module')
        $artifacts=@($mod,$renderer,$dll | ForEach-Object { [pscustomobject]@{path=$_;sha256=(Get-FileHash $_).Hash} })
        $complete=(Get-PreviewModConfig)
        foreach ($section in @('Colour','Controls','Holsters','Squad','Throwables','Comfort','Sights','Interact','Vent','Hud',
            'Mako','Cockpit','Galaxy','WorldUi','Game','SquadContext','SquadOrders','Voice','PowerWheel','Cover','Reload','Hair')) {
            $complete += "[$section]`r`nenabled=1`r`n"
        }
        $markers="hands: calibration pitch 0`r`ncolour: profile auto`r`n"
        [IO.File]::WriteAllText($log,$markers)
        $started=[DateTime]::UtcNow.AddSeconds(-1)
        # Stale markers and incomplete blocks must never become readiness.
        Reject { Wait-PreviewInitializedConfig $bin $artifacts @($log) @{} $started {} -TimeoutSeconds 2 }
        [IO.File]::WriteAllText($mod,$complete)
        $oldLogs=@{}; $oldLogs[$log]=$markers
        Reject { Wait-PreviewInitializedConfig $bin $artifacts @($log) $oldLogs $started {} -TimeoutSeconds 2 }
        # Simulate slow defaults followed by a migration; quiet time restarts on
        # the changed text. A process/lock guard executes on every observation.
        [IO.File]::WriteAllText($mod,(Get-PreviewModConfig))
        $state=@{ polls=0; migratedAt=$null }; $clock=[Diagnostics.Stopwatch]::StartNew()
        $result=Wait-PreviewInitializedConfig $bin $artifacts @((Join-Path $bin 'missing-primary.log'),$log) @{} $started {
            $state.polls++
            if ($state.polls -eq 1) { [IO.File]::AppendAllText($mod,"[Colour]`r`nprofi") }
            if ($state.polls -eq 2) { [IO.File]::WriteAllText($mod,$complete) }
            if ($state.polls -eq 4) {
                [IO.File]::AppendAllText($mod,"migration=1`r`n"); $state.migratedAt=$clock.Elapsed.TotalMilliseconds
            }
        } -TimeoutSeconds 5
        Check ($result.initializationMarkersFresh -and $result.missingSections.Count -eq 0)
        Check ($result.initializationLog -eq $log)
        Check ($result.text.EndsWith("migration=1`r`n") -and $result.stableMilliseconds -ge 1250)
        Check ($clock.Elapsed.TotalMilliseconds - $state.migratedAt -ge 1250 -and $state.polls -ge 9)
        Reject { Wait-PreviewInitializedConfig $bin $artifacts @($log) @{} $started { throw 'ownership lost' } -TimeoutSeconds 2 }
        [IO.File]::WriteAllText($mod,($complete+"[Unknown]`r`nx=1`r`n"))
        Reject { Wait-PreviewInitializedConfig $bin $artifacts @($log) @{} $started {} -TimeoutSeconds 3 }
        [IO.File]::WriteAllText($mod,$complete)
        # Drift while waiting is rejected, rather than silently establishing a new baseline.
        Reject { Wait-PreviewInitializedConfig $bin $artifacts @($log) @{} $started {
            [IO.File]::WriteAllText($dll,'changed module')
        } -TimeoutSeconds 2 }
    }
    Case 'ME2 launch waits out the mod''s first-run settings appends without opening the file' {
        $modBin = Join-Path $root 'mod-settings'; New-Item -ItemType Directory (Join-Path $modBin 'ASI') | Out-Null
        $modIni = Join-Path $modBin 'ASI\LE2MEVR.ini'; $modLog = Join-Path $modBin 'LE2MEVR.log'
        [IO.File]::WriteAllText($modIni, "[Debug]`r`nopenxrRuntime = C:\synthetic\steamxr_win64.json`r`n")
        $modMarkers = "hands: calibration pitch 90.0`r`ncolour: profile auto`r`npower wheel: settings: X opens it`r`n"
        $modOld = "[last launch] $modMarkers"
        [IO.File]::WriteAllText($modLog, $modOld)
        $modBefore = @{}; $modBefore[$modLog] = $modOld
        $modStarted = [DateTime]::UtcNow.AddSeconds(-1)
        # The last launch's markers never count, however still the file is; the bound reports instead of throwing.
        $stale = Wait-RunModSettings $modIni @($modLog) $modBefore $modStarted {} -TimeoutSeconds 1 -QuietMilliseconds 100 -PollMilliseconds 50
        Check (-not $stale.settled -and -not $stale.markerLog)
        Check ((Format-RunModSettings $stale $modIni) -match 'did not settle .*markers not seen.*may be refused')
        # The first tick: a block appended, the markers logged, a block the busy file refused appended a moment later,
        # then an exclusive writer holds the file. The wait returns only once the last append has stood still for the
        # quiet time, reading attributes only (the writer never stops it, so it can't refuse the mod's appends).
        $modState = @{ polls = 0; lastAt = $null; hold = $null }
        $modClock = [Diagnostics.Stopwatch]::StartNew()
        try {
            $settled = Wait-RunModSettings $modIni @((Join-Path $modBin 'missing-primary.log'), $modLog) $modBefore $modStarted {
                $modState.polls++
                if ($modState.polls -eq 1) {
                    [IO.File]::AppendAllText($modIni, "[Controls]`r`nsupportZone = capsule`r`n"); $modState.lastAt = $modClock.Elapsed.TotalMilliseconds
                }
                if ($modState.polls -eq 2) { [IO.File]::AppendAllText($modLog, $modMarkers) }
                if ($modState.polls -eq 5) {
                    [IO.File]::AppendAllText($modIni, "[Holsters]`r`ngripHolds = 1`r`n"); $modState.lastAt = $modClock.Elapsed.TotalMilliseconds
                    for ($try = 0; -not $modState.hold; $try++) {  # an antivirus look at the fresh file may delay it
                        try { $modState.hold = [IO.File]::Open($modIni, [IO.FileMode]::Open, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None) }
                        catch [IO.IOException] { if ($try -ge 40) { throw }; Start-Sleep -Milliseconds 25 }
                    }
                }
            } -TimeoutSeconds 10 -QuietMilliseconds 600 -PollMilliseconds 50
        } finally { if ($modState.hold) { $modState.hold.Dispose() } }
        Check ($settled.settled -and $settled.markerLog -eq $modLog)
        Check ($modClock.Elapsed.TotalMilliseconds - $modState.lastAt -ge 600 -and $settled.quietMilliseconds -ge 600)
        Check ($settled.length -eq (Get-Item -LiteralPath $modIni).Length -and $settled.length -gt $settled.lengthBefore)
        Check ((Format-RunModSettings $settled $modIni) -match '^mod settings settled: LE2MEVR\.ini unchanged for ')
        # A later launch: the file complete long ago, this launch's markers come: settled without another quiet wait.
        $modOld = [IO.File]::ReadAllText($modLog); $modBefore[$modLog] = $modOld
        (Get-Item -LiteralPath $modIni).LastWriteTimeUtc = [DateTime]::UtcNow.AddMinutes(-5)
        $modState.polls = 0
        $again = Wait-RunModSettings $modIni @($modLog) $modBefore $modStarted {
            $modState.polls++
            if ($modState.polls -eq 2) { [IO.File]::AppendAllText($modLog, $modMarkers) }
        } -TimeoutSeconds 10 -QuietMilliseconds 600 -PollMilliseconds 50
        Check ($again.settled -and $again.length -eq $again.lengthBefore -and $again.waitedMilliseconds -lt 2000)
        # A file written on every look never settles: bounded, reported.
        $busy = Wait-RunModSettings $modIni @($modLog) @{} $modStarted {
            [IO.File]::AppendAllText($modIni, "; still writing`r`n")
        } -TimeoutSeconds 1 -QuietMilliseconds 300 -PollMilliseconds 50
        Check (-not $busy.settled -and $busy.markerLog -eq $modLog -and $busy.length -gt $busy.lengthBefore)
        Check ((Format-RunModSettings $busy $modIni) -match 'markers seen in LE2MEVR\.log')
        # Lost ownership (the lock, the game) and a missing settings file stop the wait.
        Reject { Wait-RunModSettings $modIni @($modLog) @{} $modStarted { throw 'ownership lost' } -TimeoutSeconds 2 }
        Reject { Wait-RunModSettings (Join-Path $modBin 'ASI\missing.ini') @($modLog) @{} $modStarted {} -TimeoutSeconds 1 }
        Check ((Get-RunModLogs 'C:\synthetic\Win64' LE2)[0] -eq 'C:\synthetic\Win64\Logs\LE2MEVR.log')
        Check ((Get-RunModLogs 'C:\synthetic\Win64' LE2)[1].EndsWith('MEVR\LE2MEVR.log'))
    }
    Case 'preview bisection options preserve explicit mono and reject malformed metadata' {
        Check ((Get-PreviewOptions ([pscustomobject]@{})).mode -eq 4)
        $options = Get-PreviewOptions ([pscustomobject]@{ previewRendererMode=0; previewDiagnostics=$true })
        Check ($options.mode -eq 0 -and $options.diagnostics)
        foreach ($bad in @('0', $false, 1, 3, 5, $null)) {
            Reject { Get-PreviewOptions ([pscustomobject]@{ previewRendererMode=$bad }) }
        }
        Reject { Get-PreviewOptions ([pscustomobject]@{ previewDiagnostics='false' }) }
        Reject { Get-PreviewRendererConfig 1 }
        $bin=Join-Path $root 'preview-bisect'; New-Item -ItemType Directory (Join-Path $bin 'ASI') | Out-Null
        [IO.File]::WriteAllText((Join-Path $bin 'ASI\LE3MEVR.ini'),(Get-PreviewModConfig))
        [IO.File]::WriteAllText((Join-Path $bin 'MELE3VR.ini'),(Get-PreviewRendererConfig 0 $true))
        Assert-PreviewConfig $bin 0 $true
        Reject { Assert-PreviewConfig $bin }
        Reject { Assert-PreviewConfig $bin 2 $true }
        Reject { & "$PSScriptRoot\prep.ps1" -Holder synthetic -Game LE3 -DesktopDump -PreviewRendererMode 0 }
    }
    Case 'preview mirror comparison binds actual cadence and rejects invalid or changed options' {
        Check ((Get-PreviewOptions ([pscustomobject]@{})).mirrorEvery -eq 8)
        Check ((Get-PreviewOptions ([pscustomobject]@{previewMirrorEvery=1})).mirrorEvery -eq 1)
        foreach ($bad in @('1', $true, 0, 3, 16, $null)) {
            Reject { Get-PreviewOptions ([pscustomobject]@{previewMirrorEvery=$bad}) }
        }
        Reject { & "$PSScriptRoot\prep.ps1" -Holder synthetic -Game LE3 -DesktopDump -PreviewMirrorEvery 1 }
        $bin=Join-Path $root 'preview-mirror'; New-Item -ItemType Directory (Join-Path $bin 'ASI') | Out-Null
        [IO.File]::WriteAllText((Join-Path $bin 'ASI\LE3MEVR.ini'),(Get-PreviewModConfig))
        [IO.File]::WriteAllText((Join-Path $bin 'MELE3VR.ini'),(Get-PreviewRendererConfig 4 $true 1))
        Assert-PreviewConfig $bin 4 $true 1
        Reject { Assert-PreviewConfig $bin 4 $true 8 }
        Check ((Get-PreviewRendererConfig 4 $true 1) -match 'MirrorPresentEvery=1\r?\n')
    }
    Case 'preview eye frustum and render size bind the renderer file and reject malformed or changed options' {
        # A record without the options is a stretch from before them: mode 1 at 3072x1728.
        $defaults = Get-PreviewOptions ([pscustomobject]@{})
        Check (-not $defaults.eyeFrustum -and $defaults.renderSize -eq '3072x1728')
        # ME3's defaults since 2026-11-17 (question 17): each eye's own frustum, 3072x2216; the key written either way.
        Check ((Get-PreviewRendererConfig) -match 'Diagnostics=0\r\nMetricEyeFrustum=1\r\nCineVrConvo=0')
        Check ((Get-PreviewRendererConfig) -match 'RenderW=3072\r\nRenderH=2216\r\n')
        $shared = Get-PreviewRendererConfig 4 $false 8 $false '3072x1728'
        Check ($shared -match 'RenderW=3072\r\nRenderH=1728\r\n' -and $shared -match 'Diagnostics=0\r\nMetricEyeFrustum=0\r\nCineVrConvo=0')
        $tall = Get-PreviewRendererConfig 4 $false 8 $true '3072x2216'
        Check ($tall -match 'RenderW=3072\r\nRenderH=2216\r\n' -and $tall -match 'Diagnostics=0\r\nMetricEyeFrustum=1\r\nCineVrConvo=0')
        Check ($tall -ceq (Get-PreviewRendererConfig))
        foreach ($bad in @('3072x1727', '4054x1728', '1024x2216', '9000x1728', '3072*1728', '')) {
            Reject { Get-PreviewRenderSize $bad }
            Reject { Get-PreviewOptions ([pscustomobject]@{previewRenderSize=$bad}) }
        }
        Reject { Get-PreviewOptions ([pscustomobject]@{previewEyeFrustum='true'}) }
        Reject { Get-PreviewOptions ([pscustomobject]@{previewRenderSize=3072}) }
        Reject { & "$PSScriptRoot\prep.ps1" -Holder synthetic -Game LE3 -DesktopDump -PreviewEyeFrustum }
        Reject { & "$PSScriptRoot\prep.ps1" -Holder synthetic -Game LE3 -DesktopDump -PreviewSharedWindow }
        Reject { & "$PSScriptRoot\prep.ps1" -Holder synthetic -Game LE3 -DesktopDump -PreviewEyeFrustum -PreviewSharedWindow }
        Reject { & "$PSScriptRoot\prep.ps1" -Holder synthetic -Game LE3 -DesktopDump -PreviewRenderSize 3072x2216 }
        $bin=Join-Path $root 'preview-frustum'; New-Item -ItemType Directory (Join-Path $bin 'ASI') | Out-Null
        [IO.File]::WriteAllText((Join-Path $bin 'ASI\LE3MEVR.ini'),(Get-PreviewModConfig))
        [IO.File]::WriteAllText((Join-Path $bin 'MELE3VR.ini'),$tall)
        Assert-PreviewConfig $bin 4 $false 8 $true '3072x2216'
        Assert-PreviewConfig $bin
        Reject { Assert-PreviewConfig $bin 4 $false 8 $false '3072x2216' }
        Reject { Assert-PreviewConfig $bin 4 $false 8 $true '3072x1728' }
        [IO.File]::WriteAllText((Join-Path $bin 'MELE3VR.ini'),$shared)
        Assert-PreviewConfig $bin 4 $false 8 $false '3072x1728'
        Reject { Assert-PreviewConfig $bin }
    }
    Case 'the installed ME3 renderer ini is the preview default without its diagnostics' {
        # src/halcyon/le3/runtime/MELE3VR.ini: what tools/deploy-asi.ps1 and MEVR Setup install next to MassEffect3.exe.
        $installed = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\..\src\halcyon\le3\runtime\MELE3VR.ini')) -replace '\r?\n', "`r`n"
        $settings = ($installed -split '(?<=\n)' | Where-Object { -not $_.StartsWith(';') }) -join ''
        Check ($settings -ceq ((Get-PreviewRendererConfig) -replace 'Diagnostics=0\r\n', ''))
        Check ($installed -match 'RenderW=3072\r\nRenderH=2216\r\n' -and $installed -match 'MetricEyeFrustum=1\r\n')
    }
    Case 'renderer readiness marker must be fresh rather than replayed old log content' {
        $path=Join-Path $root 'preview.log'; $marker='[ME3XR] VR session ready; starting frame submission.'
        [IO.File]::WriteAllText($path,$marker); $started=[DateTime]::UtcNow.AddSeconds(-1)
        Check (-not (Test-RunFreshMarker $path $marker $started $marker))
        [IO.File]::AppendAllText($path,"`nnew unrelated line")
        Check (-not (Test-RunFreshMarker $path $marker $started $marker))
        [IO.File]::AppendAllText($path,"`n$marker")
        Check (Test-RunFreshMarker $path $marker $started $marker)
        Check (-not (Test-RunFreshMarker $path '' ([DateTime]::UtcNow.AddMinutes(1)) $marker))
    }
    Case 'preview VR adoption rejects replaced PID time path and unowned helpers' {
        $when=[DateTime]::UtcNow
        $server=[pscustomobject]@{Id=100;ProcessName='vrserver';Path='C:\Program Files (x86)\Steam\steamapps\common\SteamVR\bin\win64\vrserver.exe';StartTime=$when;HasExited=$false}
        $processSet=@($server)
        function Get-Process {
            param($Name,[int]$Id,$ErrorAction)
            if ($PSBoundParameters.ContainsKey('Id')) { return @($processSet | Where-Object { $_.Id -eq $Id }) }
            return $processSet
        }
        $session=[pscustomobject]@{previewStartedUtc=$when.AddSeconds(-1).ToString('o')}
        $recorded=@(Get-PreviewVrProcesses $session $true); Check ($recorded.Count -eq 1)
        $session | Add-Member -NotePropertyName previewProcesses -NotePropertyValue $recorded
        Check (@(Get-PreviewVrProcesses $session).Count -eq 1)
        $server.Id=101; Reject { Get-PreviewVrProcesses $session $true }; $server.Id=100
        $server.StartTime=$when.AddSeconds(1); Reject { Get-PreviewVrProcesses $session $true }; $server.StartTime=$when
        $oldPath=$server.Path; $server.Path='C:\other\vrserver.exe'; Reject { Get-PreviewVrProcesses $session $true }; $server.Path=$oldPath
        $helper=[pscustomobject]@{Id=102;ProcessName='vrcompositor';Path='C:\Program Files (x86)\Steam\steamapps\common\SteamVR\bin\win64\vrcompositor.exe';StartTime=$when;HasExited=$false}
        $processSet=@($server,$helper)
        Reject { Get-PreviewVrProcesses $session }
        Check (@(Get-PreviewVrProcesses $session $true).Count -eq 2)
        $processSet=@($helper); Reject { Get-PreviewVrProcesses $session $true }
        $processSet=@($server,$server); Reject { Get-PreviewVrProcesses $session $true }
    }
    Case 'preview skips exited helpers but refuses live unreadable identities' {
        $when=[DateTime]::UtcNow
        $server=[pscustomobject]@{Id=100;ProcessName='vrserver';Path='C:\Program Files (x86)\Steam\steamapps\common\SteamVR\bin\win64\vrserver.exe';StartTime=$when;HasExited=$false}
        $helper=[pscustomobject]@{Id=102;ProcessName='vrstartup';Path=$null;StartTime=$when;HasExited=$true}
        $processSet=@($server,$helper)
        $liveSet=@($server)
        function Get-Process {
            param($Name,[int]$Id,$ErrorAction)
            if ($PSBoundParameters.ContainsKey('Id')) { return @($liveSet | Where-Object { $_.Id -eq $Id }) }
            return $processSet
        }
        $session=[pscustomobject]@{previewStartedUtc=$when.AddSeconds(-1).ToString('o')}
        Check (@(Get-PreviewVrProcesses $session $true).Count -eq 1)
        $helper.HasExited=$false # disappeared after enumeration, before resolving ID
        Check (@(Get-PreviewVrProcesses $session $true).Count -eq 1)
        $liveSet=@($server,$helper)
        Reject { Get-PreviewVrProcesses $session $true }
        $replacement=[pscustomobject]@{Id=102;ProcessName='different';Path=$server.Path;StartTime=$when;HasExited=$false}
        $liveSet=@($server,$replacement)
        Reject { Get-PreviewVrProcesses $session $true }
    }
    Case 'the stop asks again until a slow teardown ends, gives up after its waits, and judges an exiting process by what reads' {
        $when = [DateTime]::new(2026, 11, 27, 12, 0, 0, [DateTimeKind]::Utc)
        $recorded = [pscustomobject]@{ pid = 42; path = 'C:\game\MassEffect2.exe'; startedUtc = $when.ToString('o') }
        function New-Slow([int]$exitAfterWaits) {
            $p = [pscustomobject]@{ Id = 42; HasExited = $false; Waits = 0; Asks = @(); ExitAfter = $exitAfterWaits }
            $p | Add-Member -MemberType ScriptMethod -Name WaitForExit -Value {
                param($ms) $this.Waits++; if ($this.Waits -ge $this.ExitAfter) { $this.HasExited = $true }; return $this.HasExited }
            return $p
        }
        function Get-Process { param([int]$Id, $ErrorAction) return [pscustomobject]@{ Id = 42 } }   # still listed until HasExited
        $slow = New-Slow 2
        $ask = { param($n) $slow.Asks += $n }.GetNewClosure()
        Check (Stop-RunProcess $slow $ask @(1, 1, 1))
        Check ($slow.Waits -eq 2 -and (@($slow.Asks) -join ',') -eq '0,1')
        $stuck = New-Slow 99
        $ask = { param($n) $stuck.Asks += $n; throw 'access denied' }.GetNewClosure()
        Check (-not (Stop-RunProcess $stuck $ask @(1, 1, 1)))
        Check ($stuck.Waits -eq 3 -and (@($stuck.Asks) -join ',') -eq '0,1,2')
        $live = [pscustomobject]@{ Id = 42; Path = $recorded.path; StartTime = $when }
        Assert-RunProcessForStop $live $recorded $recorded.path
        $exiting = [pscustomobject]@{ Id = 42; Path = $null; StartTime = $when }
        Assert-RunProcessForStop $exiting $recorded $recorded.path
        Reject { Assert-RunProcess $exiting $recorded $recorded.path }
        $gone = [pscustomobject]@{ Id = 42; Path = $null } | Add-Member -MemberType ScriptProperty -Name StartTime -Value { throw 'no handle' } -PassThru
        Assert-RunProcessForStop $gone $recorded $recorded.path
        Reject { Assert-RunProcessForStop ([pscustomobject]@{ Id = 43; Path = $recorded.path; StartTime = $when }) $recorded $recorded.path }
        Reject { Assert-RunProcessForStop ([pscustomobject]@{ Id = 42; Path = 'C:\other\MassEffect2.exe'; StartTime = $when }) $recorded $recorded.path }
        Reject { Assert-RunProcessForStop ([pscustomobject]@{ Id = 42; Path = $null; StartTime = $when.AddSeconds(5) }) $recorded $recorded.path }
        Reject { Assert-RunProcessForStop $live $null $recorded.path }
    }
    Case 'ME3 crossings: the places from the nav graph, both ways once, middle spec first (me3-crossings.ps1)' {
        $scan = Join-Path $root 'nav-ProEar.jsonl'
        $lines = @(
            '{"kind":"package","package":"BioD_ProEar_200"}',
            '{"kind":"crossing","move":"vault","package":"P","spec":"S1","from":"A1","to":"B1","fromAt":[0,0,0],"toAt":[176,0,0],"fromRegion":5,"toRegion":9,"need":"bridge"}',
            '{"kind":"crossing","move":"vault","package":"P","spec":"S2","from":"B1","to":"A1","fromAt":[176,0,0],"toAt":[0,0,0],"fromRegion":9,"toRegion":5,"need":"bridge"}',
            '{"kind":"crossing","move":"vault","package":"P","spec":"S3","from":"A2","to":"B2","fromAt":[0,300,0],"toAt":[176,300,0],"fromRegion":5,"toRegion":9,"need":"bridge"}',
            '{"kind":"crossing","move":"climbUp","package":"Q","spec":"C1","from":"L","to":"H","fromAt":[1000,0,100],"toAt":[1000,64,180],"fromRegion":5,"toRegion":7,"need":"unpathed"}',
            '{"kind":"crossing","move":"climbUp","package":"Q","spec":"C2","from":"L2","to":"H2","fromAt":[2000,0,100],"toAt":[2000,64,180],"fromRegion":3,"toRegion":4,"need":"optional"}',
            '{"kind":"crossing","move":"gapJump","package":"Q","spec":"J1","from":"J","to":"K","fromAt":[0,0,0],"toAt":[400,0,0],"fromRegion":1,"toRegion":2,"need":"bridge"}',
            '{"kind":"crossing","move":"ladder","package":"Q","spec":"D1","from":"BioD.TheWorld.PersistentLevel.SFXNav_LadderNode_4","to":"N5","fromAt":[0,0,0],"toAt":[100,0,300],"fromRegion":1,"toRegion":8,"need":"bridge"}'
        )
        [IO.File]::WriteAllLines($scan, $lines)
        $crossings = @(Read-Me3Crossings @($scan))
        Check ($crossings.Count -eq 7 -and $crossings[0].level -eq 'ProEar')
        $places = @(Get-Me3Places $crossings)
        Check ($places.Count -eq 2)                                     # the vault (three specs, both ways: one place) and the climb
        Check ($places[0].move -eq 'vault' -and $places[0].regions -eq '5-9' -and $places[0].specs.Count -eq 3)
        Check ($places[0].specs[0].spec -eq 'S1' -or $places[0].specs[0].spec -eq 'S2')  # nearer the starts' centre than S3
        Check ($places[0].specs[2].spec -eq 'S3')
        Check ($places[1].move -eq 'climbUp' -and $places[1].need -eq 'unpathed' -and $places[1].index -eq 1)
        Check (@(Get-Me3Places $crossings -Moves @('ladder')).Count -eq 1)
        # A climb up upward first, though the spec from the top is nearer the starts' centre.
        $both = @(
            ('{"kind":"crossing","move":"climbUp","package":"Q","spec":"Down","from":"H","to":"L","fromAt":[0,64,180],"toAt":[0,0,100],"fromRegion":2,"toRegion":1,"need":"bridge"}' | ConvertFrom-Json),
            ('{"kind":"crossing","move":"climbUp","package":"Q","spec":"Up","from":"L","to":"H","fromAt":[0,-300,100],"toAt":[0,64,180],"fromRegion":1,"toRegion":2,"need":"bridge"}' | ConvertFrom-Json),
            ('{"kind":"crossing","move":"climbUp","package":"Q","spec":"Down2","from":"H2","to":"L2","fromAt":[0,60,180],"toAt":[0,0,100],"fromRegion":2,"toRegion":1,"need":"bridge"}' | ConvertFrom-Json))
        foreach ($b in $both) { $b | Add-Member -NotePropertyName level -NotePropertyValue 'KroGar' -Force }
        $climb = @(Get-Me3Places $both)
        Check ($climb.Count -eq 1 -and $climb[0].specs[0].spec -eq 'Up' -and $climb[0].specs.Count -eq 3)
        Check (@(Get-Me3Places $crossings -Needs @('optional')).Count -eq 1)
        # Where Shepard stands: BackM back from the start, away from the end, facing it.
        $stand = Get-Me3Stand $places[1].specs[0] 0.5
        Check ([Math]::Abs($stand.x - 1000) -lt 1e-6 -and [Math]::Abs($stand.y - (-50)) -lt 1e-6 -and $stand.z -eq 130)
        Check ([Math]::Abs($stand.yaw - 90) -lt 1e-6)
        $v = Get-Me3Stand $crossings[0] 0.6
        Check ([Math]::Abs($v.x - (-60)) -lt 1e-6 -and [Math]::Abs($v.yaw) -lt 1e-6)
        Check ((Get-Me3ActionIds 'climbUp') -contains 33 -and (Get-Me3ActionIds 'vault') -contains 31 -and (Get-Me3ActionIds 'vault') -contains 32)
    }
    Case 'ME3 crossings: the verdict of a try and the chunks it waits for (me3-crossings.ps1)' {
        $vault = [pscustomobject]@{ move = 'vault'; fromAt = @(0, 0, 0); toAt = @(176, 0, 0) }
        $climb = [pscustomobject]@{ move = 'climbUp'; fromAt = @(0, 0, 100); toAt = @(0, 64, 180) }
        $before = [pscustomobject]@{ x = -60; y = 0; z = 130 }
        $r = Test-Me3Crossed $vault $before ([pscustomobject]@{ x = 190; y = 0; z = 130 }) @(0, 31, 31) @()
        Check ($r.crossed -and $r.began -and $r.farSide)
        $r = Test-Me3Crossed $vault $before ([pscustomobject]@{ x = 20; y = 0; z = 130 }) @(31) @()
        Check (-not $r.crossed -and $r.began -and -not $r.farSide -and $r.why -match 'from the far end')
        $r = Test-Me3Crossed $vault $before ([pscustomobject]@{ x = 190; y = 0; z = 130 }) @(33) @()
        Check (-not $r.crossed -and -not $r.began -and $r.why -match 'no vault or climb')
        $r = Test-Me3Crossed $vault $before ([pscustomobject]@{ x = 190; y = 0; z = 130 }) @() @('traversal LE3: double tap: MantleCover(X) began the game''s custom action 31 (y)')
        Check ($r.crossed)
        $r = Test-Me3Crossed $climb ([pscustomobject]@{ x = 0; y = -60; z = 130 }) ([pscustomobject]@{ x = 0; y = 70; z = 150 }) @(33) @()
        Check (-not $r.crossed -and $r.why -match 'rose 20 of 80')
        $r = Test-Me3Crossed $climb ([pscustomobject]@{ x = 0; y = -60; z = 130 }) ([pscustomobject]@{ x = 0; y = 70; z = 215 }) @(33) @()
        Check ($r.crossed)
        # Before read while Shepard was still held over the place: the log's own rise decides, either way.
        $held = [pscustomobject]@{ x = 0; y = -60; z = 400 }
        $r = Test-Me3Crossed $climb $held ([pscustomobject]@{ x = 0; y = 70; z = 215 }) @(33) @('traversal LE3: #4 climb up (request climb) ended after 1.12 s: the pawn went 1.35 m flat and rose 1.13 m; target X')
        Check ($r.crossed)
        $r = Test-Me3Crossed $climb $held ([pscustomobject]@{ x = 0; y = 70; z = 215 }) @(33) @('traversal LE3: #4 climb up (request climb) ended after 1.12 s: the pawn went 1.35 m flat and rose 0.10 m; target X')
        Check (-not $r.crossed -and $r.why -match 'rose 10 of 80')
        Check (-not (Test-Me3Crossed $vault $before $null @(31) @()).crossed)
        Check (@(Select-Me3TraversalLines @('a', 'x traversal LE3: y', 'traversal climb: z', 'traversal: ME2')).Count -eq 2)
        $chunks = "3 streaming levels (package loaded visible shouldLoad shouldShow)`nBioD_ProEar_200 loaded=1 visible=0 shouldLoad=1 shouldShow=1`nBioD_ProEar_200Art loaded=1 visible=1 shouldLoad=1 shouldShow=1"
        Check ((Get-Me3ChunkState $chunks 'BioD_ProEar_200').loaded -and -not (Get-Me3ChunkState $chunks 'BioD_ProEar_200').visible)
        Check (-not (Test-Me3ChunkReady $chunks 'BioD_ProEar_200' 'ProEar'))
        Check (Test-Me3ChunkReady $chunks 'BioD_ProEar_200Art' 'ProEar')
        Check ($null -eq (Get-Me3ChunkState $chunks 'BioD_ProEar_300'))
        Check (Test-Me3ChunkReady $chunks 'BioP_ProEar' 'ProEar')       # the persistent level's own package
        # The design level and its art level both (Menae's fall: the BioD_ visible, the BioA_ still out; lane BETA8).
        $art = "BioD_KroGar_600WalkA loaded=1 visible=1 shouldLoad=1 shouldShow=1`nBioA_KroGar_600WalkA loaded=1 visible=0 shouldLoad=1 shouldShow=1"
        Check ((Get-Me3ArtPackage 'BioD_KroGar_600WalkA') -eq 'BioA_KroGar_600WalkA')
        Check ($null -eq (Get-Me3ArtPackage 'BioP_KroGar'))
        Check (-not (Test-Me3ChunkReady $art 'BioD_KroGar_600WalkA' 'KroGar'))
        Check (Test-Me3ChunkReady ($art -replace 'visible=0', 'visible=1') 'BioD_KroGar_600WalkA' 'KroGar')
        Check (Test-Me3ChunkReady "BioD_KroGar_600WalkA loaded=1 visible=1" 'BioD_KroGar_600WalkA' 'KroGar')   # no art level listed
        # The ladder's index in `mevr traversal climb ladders` (the class before the path: lane BETA8's first run found none).
        $ladders = "traversal climb: 3 ladder nodes`n  0 SFXNav_LadderNode BioD_ProEar_200.TheWorld.PersistentLevel.SFXNav_LadderNode_4: (-1, 2, 3) -> (4, 5, 6), +6.20 m`n" +
            "  1 SFXNav_LadderNode BioD_ProEar_200.TheWorld.PersistentLevel.SFXNav_LadderNode_40: (-1, 2, 3) -> (4, 5, 6), -6.20 m`n" +
            "  2 SFXNav_LadderNode BioD_ProEar_200.TheWorld.PersistentLevel.SFXNav_LadderNode_7: (-1, 2, 3) -> (4, 5, 6), -4.00 m"
        Check ((Find-Me3LadderIndex $ladders 'SFXNav_LadderNode_4') -eq 0)
        Check ((Find-Me3LadderIndex $ladders 'SFXNav_LadderNode_40') -eq 1)
        Check ((Find-Me3LadderIndex $ladders 'SFXNav_LadderNode_7') -eq 2)
        Check ((Find-Me3LadderIndex $ladders 'SFXNav_LadderNode_5') -eq -1)
    }
    Case 'Hitbox A/B: the traced calls, the halves by the log clock, shots and hits once each, the verdict (hitbox-ab.ps1)' {
        Check ((Get-HitboxLogTime '[13:49:57.911] [info] x') -eq (13 * 3600 + 49 * 60 + 57.911))
        Check ($null -eq (Get-HitboxLogTime 'no clock'))
        $l = @(
            '[10:00:00.000] [info] test loop: replaying C:\x\round-0.mevrrec (900 frames, 30.0 s)'
            '[10:00:01.000] [info] call trace: script SFXGame.SFXWeapon.InstantFire on SFXWeapon_AssaultRifle_Avenger SFXWeapon_AssaultRifle_Avenger_3 <- SFXGame.SFXWeapon.FireAmmunition'
            '[10:00:01.001] [info] call trace: script Engine.Weapon.InstantFire on SFXWeapon_AssaultRifle_Avenger SFXWeapon_AssaultRifle_Avenger_3 <- SFXGame.SFXWeapon.InstantFire'
            '[10:00:01.002] [info] call trace: script SFXGame.SFXPawn_Player.TakeDamage on SFXPawn_PlayerSoldier SFXPawn_PlayerSoldier_0 <- SFXGame.SFXWeapon.ProcessInstantHit'
            '[10:00:01.003] [info] call trace: script SFXGame.SFXPawn.TakeDamage on SFXPawn_PlayerSoldier SFXPawn_PlayerSoldier_0 <- SFXGame.SFXPawn_Player.TakeDamage'
            '[10:00:01.004] [info] call trace: script SFXGame.SFXWeapon.ProcessInstantHit on SFXWeapon_AssaultRifle_Avenger SFXWeapon_AssaultRifle_Avenger_3 <- SFXGame.SFXWeapon.InstantFire'
            '[10:00:02.000] [info] call trace: event  Engine.Actor.TakeDamage on BioPawn BioPawn_7 <- native code'
            '[10:00:15.200] [info] call trace: script SFXGame.SFXWeapon.InstantFire on SFXWeapon_AssaultRifle_Avenger SFXWeapon_AssaultRifle_Avenger_3 <- SFXGame.SFXWeapon.FireAmmunition'
            '[10:00:16.000] [info] call trace: script SFXGame.SFXWeapon.InstantFire on SFXWeapon_AssaultRifle_Avenger SFXWeapon_AssaultRifle_Avenger_3 <- SFXGame.SFXWeapon.FireAmmunition'
            '[10:00:16.001] [info] call trace: script SFXGame.SFXPawn_Player.TakeDamage on SFXPawn_PlayerSoldier SFXPawn_PlayerSoldier_0 <- SFXGame.SFXWeapon.ProcessInstantHit'
            '[10:00:31.000] [info] call trace: script SFXGame.SFXWeapon.InstantFire on SFXWeapon_AssaultRifle_Avenger SFXWeapon_AssaultRifle_Avenger_3 <- SFXGame.SFXWeapon.FireAmmunition'
            '[10:00:05.000] [info] call trace: on for 6.0 s (calls whose path holds takedamage)'
        )
        $calls = @($l | ForEach-Object { Read-HitboxCall $_ } | Where-Object { $_ })
        Check ($calls.Count -eq 10)
        Check ($calls[0].short -eq 'InstantFire' -and $calls[0].class -eq 'SFXWeapon_AssaultRifle_Avenger' -and $calls[0].fromShort -eq 'FireAmmunition')
        Check ($calls[5].kind -eq 'event' -and $calls[5].name -eq 'BioPawn_7' -and $calls[5].from -eq 'native code')
        $start = Get-HitboxLogTime $l[0]
        $halves = @(Get-HitboxHalves $start 15 0.5 'stand')
        Check ($halves.Count -eq 2 -and $halves[0].half -eq 'stand' -and $halves[1].half -eq 'step')
        Check ($halves[0].to -eq $start + 15 -and $halves[1].from -eq $start + 15.5 -and $halves[1].to -eq $start + 30)
        Check ((@(Get-HitboxHalves $start 15 0.5 'step'))[1].half -eq 'stand')
        $a = Measure-HitboxHalf $calls $halves[0].from $halves[0].to 'SFXPawn_PlayerSoldier_0'
        Check ($a.shots -eq 1 -and $a.hits -eq 1 -and $a.otherHits -eq 1 -and $a.impacts -eq 1)   # super calls once, the most derived TakeDamage once
        $b = Measure-HitboxHalf $calls $halves[1].from $halves[1].to 'SFXPawn_PlayerSoldier_0'
        Check ($b.shots -eq 1 -and $b.hits -eq 1)   # 15.2 s falls in the step's ease, 31 s after the round
        $v = Get-HitboxVerdict 40 20 40 18
        Check ($v.verdict -eq 'drawn body' -and [Math]::Abs($v.ratio - 0.9) -lt 1e-9)
        Check ((Get-HitboxVerdict 40 20 40 1).verdict -eq 'pawn')
        Check ((Get-HitboxVerdict 40 20 40 6).verdict -eq 'undecided')
        Check ((Get-HitboxVerdict 40 2 40 2).verdict -eq 'undecided')   # too few hits standing
        Check ((Get-HitboxVerdict 0 0 0 0).verdict -eq 'undecided')
        $snap = '{"tag":"hitbox-0-step","mod":{"torso":{"settings":{"leanM":0.2},"result":{"bodySlideM":0.58,"slideCapped":false}}}}' | ConvertFrom-Json
        Check ([Math]::Abs((Find-HitboxSlide $snap) - 0.58) -lt 1e-9)
        Check ($null -eq (Find-HitboxSlide ('{"tag":"x","mod":{}}' | ConvertFrom-Json)))
    }
    "$count offline runner tests passed"
} finally {
    $resolved = [IO.Path]::GetFullPath($root)
    if (-not $resolved.StartsWith($base + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Unsafe test cleanup path' }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}

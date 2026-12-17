# SPDX-License-Identifier: MIT
# A short pull of the left trigger opens the game's weapon wheel and never casts a power (gamepad::HoldForWheel): the sequels'
# LB is Console_WeaponWheelAndQuickPower1, quick power 1 on a tap under 0.3 s. With a stretch open (prep.ps1, launch.ps1,
# load.ps1) and Shepard on foot where combat is allowed, replays a 0.12 s pull and a 0.8 s one while a call trace logs every
# call whose path holds WeaponWheel or TryUsePower. Then the canary: the left grip as LB ([Squad] enabled = 0, [Controls]
# leftGripAway = lb: no hold there) tapped for 0.12 s must show TryUsePower (else the check can't see the cast at all); the keys
# are put back. Then each weapon in -Weapons is drawn (`mevr weapon`) and the log's type and sight lines kept: an SMG or a
# heavy weapon must be named. Results in the stretch's session folder, trigger-wheel-<time>\.
#
#   tools\le2-halcyon-run\trigger-wheel.ps1 -Holder <you> [-Game LE3] [-NoCanary] [-Weapons smg,heavy]
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('LE2', 'LE3')][string]$Game = 'LE2',
    [switch]$NoCanary,
    [string]$Weapons = 'smg,heavy'
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\..\common.ps1"
$W = (Resolve-Path "$PSScriptRoot\..\..").Path
$name = if ($Game -eq 'LE3') { 'ME3' } else { 'ME2' }
$current = Join-Path $env:LOCALAPPDATA ("MEVR\sessions\{0}-current.json" -f $Game.ToLowerInvariant())
if (-not (Test-Path -LiteralPath $current)) { throw "no $name stretch is open: prep.ps1, launch.ps1, load.ps1 first" }
$open = Get-Content -LiteralPath $current -Raw | ConvertFrom-Json
if ($open.holder -ne $Holder) { throw "the open $name stretch is held by '$($open.holder)', not '$Holder'" }
if (-not (Get-Process ("MassEffect" + $Game.Substring(2)) -ErrorAction SilentlyContinue)) { throw "$name is not running" }
$out = Join-Path $open.session ('trigger-wheel-' + (Get-Date -Format 'HHmmss'))
New-Item -ItemType Directory -Force $out | Out-Null
$bin = Get-MELEBinDir (Find-MELEInstall).Root $Game
$log = Join-Path $bin ("Logs\{0}MEVR.log" -f $Game)
$ini = Join-Path $bin ("ASI\{0}MEVR.ini" -f $Game)

function Ask([string]$command) {
    $text = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W 'tools\console.ps1') $command -TimeoutSeconds 10 2>$null
    $joined = ($text | Where-Object { $_ }) -join "`n"
    Add-Content -LiteralPath (Join-Path $out 'console.txt') -Value "> $command`n$joined`n"
    return $joined
}
function Tool([string]$tool, [string[]]$arguments) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $W "tools\$tool") @arguments
}
function ReadLog {
    $stream = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
    $reader = New-Object IO.StreamReader($stream)
    try { return @($reader.ReadToEnd() -split "`r?`n" | Where-Object { $_ -ne '' }) } finally { $reader.Close() }
}
Add-Type -Namespace MevrTriggerWheel -Name Ini -MemberDefinition '[DllImport("kernel32.dll", CharSet = CharSet.Unicode)] public static extern bool WritePrivateProfileString(string s, string k, string v, string f);' -ErrorAction SilentlyContinue
$verdicts = New-Object System.Collections.Generic.List[string]
function Verdict([string]$what, [bool]$ok, [string]$detail) {
    $line = '{0} {1}: {2}' -f ($(if ($ok) { 'PASS' } else { 'FAIL' }), $what, $detail)
    $verdicts.Add($line)
    Write-Output $line
}
# One replayed press, the trace on meanwhile: the wheel's and the power's calls it saw.
function Press([string]$tag, [string]$press) {
    $recording = Join-Path $out ($tag + '.mevrrec')
    & python (Join-Path $W 'tools\make-power-recording.py') $recording --seconds 5 $press | Out-Null
    if ($LASTEXITCODE) { throw "the $tag recording failed" }
    $from = (ReadLog).Count
    $null = Ask 'mevr calltrace 8 weaponwheel tryusepower'
    Tool 'replay.ps1' @('-Path', $recording, '-Inputs') | Out-Null
    Start-Sleep -Seconds 6
    Tool 'replay.ps1' @('-Stop') | Out-Null
    $lines = @((ReadLog) | Select-Object -Skip $from)
    $lines | Where-Object { $_ -match 'call trace:|squad:|gamepad:' } | Set-Content -LiteralPath (Join-Path $out ($tag + '-lines.txt')) -Encoding utf8
    return [pscustomobject]@{
        began = @($lines | Where-Object { $_ -match 'call trace: on for' }).Count -gt 0
        wheel = @($lines | Where-Object { $_ -match 'call trace: (script|event)\s+\S*EnterWeaponWheel' })
        cast  = @($lines | Where-Object { $_ -match 'call trace: (script|event)\s+\S*TryUsePower' })
    }
}

Ask 'mevr state' | Write-Output
foreach ($pull in @(@('short', 'ltrigger:1.5:1.62'), @('long', 'ltrigger:1.5:2.3'))) {
    $seen = Press $pull[0] $pull[1]
    Verdict "a $($pull[0]) pull of the left trigger: the weapon wheel, no power" ($seen.began -and $seen.wheel.Count -gt 0 -and $seen.cast.Count -eq 0) (
        $(if (-not $seen.began) { 'the call trace never began' } else { "$($seen.wheel.Count) EnterWeaponWheel, $($seen.cast.Count) TryUsePower" }))
    "after it: " + (Ask 'mevr state')
}
if (-not $NoCanary) {
    $before = [IO.File]::ReadAllBytes($ini)
    try {
        [void][MevrTriggerWheel.Ini]::WritePrivateProfileString('Squad', 'enabled', '0', $ini)
        [void][MevrTriggerWheel.Ini]::WritePrivateProfileString('Controls', 'leftGripAway', 'lb', $ini)
        Start-Sleep -Seconds 2
        $canary = Press 'canary' 'lgrip:1.5:1.62'
    } finally {
        [IO.File]::WriteAllBytes($ini, $before)
    }
    Verdict 'the canary: LB tapped by the left grip, not held for the wheel: TryUsePower in the trace' ($canary.began -and $canary.cast.Count -gt 0) (
        $(if (-not $canary.began) { 'the call trace never began' } elseif ($canary.cast.Count) { $canary.cast[0] } else { 'none: the check cannot see the cast' }))
    Start-Sleep -Seconds 2
}
foreach ($weapon in @($Weapons -split ',' | Where-Object { $_ })) {
    $from = (ReadLog).Count
    $answer = Ask "mevr weapon $weapon"
    if ($answer -match 'no .* is carried') { Write-Output "SKIP ${weapon}: $answer"; $verdicts.Add("SKIP ${weapon}: $answer"); continue }
    Start-Sleep -Seconds 4
    Tool 'snapshot.ps1' @('-Count', '1', '-Tag', "type-$weapon") | Set-Content -LiteralPath (Join-Path $out "snapshot-$weapon.txt") -Encoding utf8
    $lines = @((ReadLog) | Select-Object -Skip $from | Where-Object { $_ -match 'weapon:|sights:|support|hand aim|holsters:' })
    $lines | Set-Content -LiteralPath (Join-Path $out "$weapon-lines.txt") -Encoding utf8
    $word = if ($weapon -eq 'smg') { 'SMG' } else { 'heavy weapon' }
    $typed = @($lines | Where-Object { $_ -match "(weapon|sights):.*$word" })
    Verdict "the $weapon has its type" ($typed.Count -gt 0) ($(if ($typed.Count) { $typed[0] } else { 'no line names it' }))
}
$verdicts | Set-Content -LiteralPath (Join-Path $out 'verdicts.txt') -Encoding utf8
"results: $out"

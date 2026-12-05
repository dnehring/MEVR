# SPDX-License-Identifier: MIT
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('LE1','LE2','LE3')][string]$Game,
    [Parameter(Mandatory)][string]$Holder,
    [Parameter(Mandatory)][string]$CameraReceipt,
    [ValidateRange(0,100)][int]$Strength = 75,
    [Parameter(Mandatory)][string]$Output,
    [ValidateRange(3,60)][int]$Count = 36,
    [ValidateRange(1,20)][int]$Fps = 12,
    [switch]$WithoutNeuralRuntime,
    [ValidatePattern('^mevr (activate \d+ \d+|convo pick [0-5])$')][string]$StartDialogueCommand
)
$ErrorActionPreference = 'Stop'
$tools = Split-Path $PSScriptRoot
. "$tools/common.ps1"
. "$tools/le2-halcyon-run/session-common.ps1"
function Assert-CaptureSlot {
    if ($Game -eq 'LE1') {
        $slotPath = Join-Path $MevrDataDir 'game-slot/lock.json'
        $slot = Get-Content -LiteralPath $slotPath -Raw | ConvertFrom-Json
        if ($slot.holder -ne $Holder -or !$slot.backup -or $slot.headset) {
            throw 'The protected LE1 slot must belong to this desktop capture'
        }
    } else {
        Assert-RunLock $Holder
    }
}
Assert-CaptureSlot
if (Test-Path -LiteralPath $Output) { throw 'Use a new capture folder' }
$camera = Get-Content -LiteralPath $CameraReceipt -Raw | ConvertFrom-Json
if ($camera.game -ne $Game -or !$camera.pid -or !$camera.location -or (!$camera.renderer -and !$camera.proof)) {
    throw 'The camera receipt needs this game, this process and a fixed-camera readback'
}
$install = (Find-MELEInstall).Root
$bin = Get-MELEBinDir $install $Game
$gameExe = 'MassEffect' + $Game.Substring(2)
$gameProcess = Get-Process -Id ([int]$camera.pid)
if ($gameProcess.ProcessName -ne $gameExe -or $gameProcess.Path -ine (Join-Path $bin "$gameExe.exe")) {
    throw 'Camera readback points to a different game process or install'
}
$statusPath = Join-Path $bin 'rtx-encore-logs/rtx-encore-status.json'
$logPath = Join-Path $bin 'rtx-encore-logs/rtx-encore.log'
function Assert-ControlModules {
    $gameProcess.Refresh()
    if ($gameProcess.HasExited -or @($gameProcess.Modules | Where-Object {
        $_.ModuleName -match '(?i)encore|dlssnr' -or
        ($_.ModuleName -in @('dxgi.dll','d3d11.dll') -and (Split-Path $_.FileName -Parent) -ieq $bin)
    }).Count) {
        throw 'Could not establish that the game has no neural runtime or graphics proxy'
    }
}
if ($WithoutNeuralRuntime) {
    if ($Strength -ne 0) { throw 'Capturing without the neural runtime requires strength zero' }
    Assert-ControlModules
} else {
    $status = Get-Content -LiteralPath $statusPath -Raw | ConvertFrom-Json
    $expected = if ($Strength -eq 0) { 'off' } else { 'active' }
    if ($status.process.id -ne $gameProcess.Id -or $status.api -ne 'd3d11' -or $status.neuralRendering.state -ne $expected) {
        throw "The selected game did not report RTX Encore neural rendering $expected"
    }
}

Add-Type -AssemblyName System.Drawing
if (-not ('PortraitBurst.Win32' -as [type])) {
    Add-Type -Namespace PortraitBurst -Name Win32 -MemberDefinition @'
[StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
[StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
[DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
[DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr hWnd, out RECT rect);
[DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr hWnd, ref POINT point);
[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
'@
}
$null = [PortraitBurst.Win32]::SetProcessDPIAware()
$window = $gameProcess.MainWindowHandle
if ($window -eq [IntPtr]::Zero -or [PortraitBurst.Win32]::GetForegroundWindow() -ne $window) {
    throw 'The game client must be the foreground window for the entire burst'
}
$rect = New-Object PortraitBurst.Win32+RECT
$origin = New-Object PortraitBurst.Win32+POINT
if (![PortraitBurst.Win32]::GetClientRect($window, [ref]$rect) -or
    ![PortraitBurst.Win32]::ClientToScreen($window, [ref]$origin) -or $rect.Right -le 0 -or $rect.Bottom -le 0) {
    throw 'The game did not expose a usable desktop client area'
}

$captureAt = Get-Date
$watch = [Diagnostics.Stopwatch]::StartNew()
$frames = [Collections.Generic.List[Drawing.Bitmap]]::new()
$times = [Collections.Generic.List[double]]::new()
$dialogueStart = $null
$dialogueResult = Join-Path $MevrDataDir 'console.result'
if ($StartDialogueCommand -and (Test-Path -LiteralPath (Join-Path $MevrDataDir 'console.request'))) {
    throw 'A console request was already pending before the dialogue burst'
}
try {
    for ($i = 0; $i -lt $Count; $i++) {
        $delay = [int]($i * 1000 / $Fps - $watch.Elapsed.TotalMilliseconds)
        if ($delay -gt 0) { Start-Sleep -Milliseconds $delay }
        if ([PortraitBurst.Win32]::GetForegroundWindow() -ne $window) { throw 'Foreground changed during the burst' }
        $frame = [Drawing.Bitmap]::new($rect.Right, $rect.Bottom)
        $frames.Add($frame)
        $graphics = [Drawing.Graphics]::FromImage($frame)
        try { $graphics.CopyFromScreen($origin.X, $origin.Y, 0, 0, $frame.Size) }
        finally { $graphics.Dispose() }
        if ([PortraitBurst.Win32]::GetForegroundWindow() -ne $window) { throw 'Foreground changed during the burst' }
        $times.Add($watch.Elapsed.TotalMilliseconds)
        if ($i -eq 1 -and $StartDialogueCommand) {
            if (Test-Path -LiteralPath $dialogueResult) { Remove-Item -LiteralPath $dialogueResult }
            $null = Write-MevrRequest 'console.request' $StartDialogueCommand
            $dialogueStart = $watch.Elapsed.TotalMilliseconds
        }
    }
    $endRect = New-Object PortraitBurst.Win32+RECT
    $endOrigin = New-Object PortraitBurst.Win32+POINT
    if (![PortraitBurst.Win32]::GetClientRect($window, [ref]$endRect) -or
        ![PortraitBurst.Win32]::ClientToScreen($window, [ref]$endOrigin) -or
        $endRect.Right -ne $rect.Right -or $endRect.Bottom -ne $rect.Bottom -or
        $endOrigin.X -ne $origin.X -or $endOrigin.Y -ne $origin.Y) {
        throw 'The game client changed position or size during the burst'
    }
    $evaluation = @()
    if ($Strength -gt 0) {
        $evaluation = @((Read-RunLog $logPath) -split '\r?\n' | Where-Object {
            if ($_ -match '^\[(\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}\.\d+)\].*NR evaluate -> 0x00000001.*intensity=([0-9.]+).*pass=1/1') {
                [double]$Matches[2] -eq ($Strength / 100.0) -and [DateTime]::Parse($Matches[1]) -ge $captureAt.AddSeconds(-5)
            }
        })
        if (!$evaluation.Count) { throw "No successful single-pass $Strength% evaluation was logged near the capture" }
    }
    Assert-CaptureSlot
    if ($WithoutNeuralRuntime) { Assert-ControlModules }
    $folder = New-Item -ItemType Directory -Path $Output
    $hashes = for ($i = 0; $i -lt $frames.Count; $i++) {
        $name = '{0:0000}.png' -f $i
        $file = Join-Path $folder.FullName $name
        $frames[$i].Save($file, [Drawing.Imaging.ImageFormat]::Png)
        @{ name=$name; sha256=(Get-FileHash -LiteralPath $file).Hash }
    }
    $dialogue = if ($null -ne $dialogueStart) {
        $reply = if (Test-Path -LiteralPath $dialogueResult) { [IO.File]::ReadAllText($dialogueResult) }
        @{ command=$StartDialogueCommand; sentMs=$dialogueStart; result=$reply }
    }
    @{ strength=$Strength; game=$Game; camera=$camera; time=$captureAt.ToString('o'); evaluations=$evaluation;
        dialogue=$dialogue;
        captureProvenance='desktop-sampling'; perFrameNeuralProof=$false; withoutNeuralRuntime=[bool]$WithoutNeuralRuntime;
        frameHashes=@($hashes); timesMs=$times } | ConvertTo-Json -Depth 8 |
        Set-Content -LiteralPath (Join-Path $folder.FullName 'receipt.json') -Encoding utf8
    $folder.FullName
} finally {
    foreach ($frame in $frames) { $frame.Dispose() }
}

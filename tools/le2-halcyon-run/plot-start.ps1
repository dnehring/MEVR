# SPDX-License-Identifier: MIT
# On-foot fixture startup for conversation-world.ps1. A failed check aborts the stretch.
function Start-PlotScene([string]$Holder, [string]$Fixture, [string]$Map, [string]$Level,
                         [int]$Index, [int]$Expected, [int]$Desired) {
    if ($Map -notmatch '^[A-Za-z0-9_]+$' -or $Level -notmatch '^[A-Za-z0-9_]+$' -or
        $Index -lt 0 -or $Expected -eq $Desired) { throw 'Invalid plot scene arguments' }
    $fx = Get-LoadFixture $Fixture LE2 "$PSScriptRoot\..\scene-reach-arrivals.json"
    $descriptor = Get-LoadDescriptor $fx.career $fx.file LE2
    function Read-PlotCommand([string]$line) {
        Assert-RunLock $Holder
        $raw = Steer-Ask $line
        $reply = ConvertFrom-LoadReply $raw $line
        Steer-Note $reply
        return $reply
    }
    function Read-PlotWorld {
        $state = ConvertFrom-LoadState (Read-PlotCommand 'mevr state') LE2
        if (!$state -or $state.world -notmatch ("\b" + [regex]::Escape($Map) + "\b")) { throw 'Unexpected fixture world' }
        return $state
    }
    function Test-StartHidden {
        $chunks = Read-PlotCommand "mevr stream chunks $Level"
        return $chunks -match "(?im)^$Level loaded=[01] visible=0 shouldLoad=[01] shouldShow=0$"
    }
    if (!(Test-LoadGameplay (Read-PlotWorld))) { throw 'Fixture did not start on foot' }
    Start-Sleep -Seconds 3
    if (!(Test-LoadDescriptor $descriptor (ConvertFrom-LoadDescriptor (Read-PlotCommand 'mevr savedesc')))) {
        throw 'Unexpected fixture descriptor'
    }
    if (!(Test-StartHidden)) { throw 'Start level not hidden' }
    if ((Read-PlotCommand "mevr plot int $Index") -ne "mevr plot: int $Index = $Expected") { throw 'Unexpected initial plot' }
    if (!(Test-LoadGameplay (Read-PlotWorld)) -or (Get-MevrWorldVerdict).State -ne 'drawn') { throw 'World not ready' }
    $result = Read-PlotCommand "mevr plot set-int $Index $Expected $Desired"
    if ($result -ne "mevr plot: verified int $Index = $Desired (was $Expected)") { throw 'Plot write not verified' }
    if ((Test-LoadGameplay (Read-PlotWorld)) -and (Test-StartHidden)) {
        $show = Read-PlotCommand "mevr stream show $Level on"
        if ($show -notmatch 'bShouldBeVisible 0 -> 1') { throw 'Start level refused' }
    }
}

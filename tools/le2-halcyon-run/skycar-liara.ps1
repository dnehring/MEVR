# SPDX-License-Identifier: MIT
# Replay stock passenger warnings in an already-loaded taxi. Results go to the protected run folder.
param(
    [Parameter(Mandatory)][string]$Holder,
    [ValidateSet('stock','loop','pawn')][string]$Mode = 'pawn',
    [ValidateSet(11,13,19)][int]$Transition = 13,
    [switch]$Interrupt
)
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\session-common.ps1"
$session = Read-RunSession $Holder 'LE2' $false
$out = Join-Path $session.session ("skycar-liara-{0:HHmmssfff}-{1}.txt" -f (Get-Date), $Mode)
$console = Join-Path $PSScriptRoot '..\console.ps1'

function Ask([string[]]$Commands) {
    $reply = (& $console @Commands) -join "`n"
    if (!$reply) { throw 'The game console returned no response.' }
    Add-Content -LiteralPath $out -Value $reply
    return $reply
}

$state = Ask 'mevr state'
if ($state -notmatch 'world World BioP_Exp1Lvl2\.TheWorld; pawn SFXVehicleHover_TaxiCab') {
    throw 'Start the Lair chase and take control of the taxi once before replaying a warning.'
}
Ask 'mevr skycarliara status' | Out-Null
$modeReply = Ask "mevr skycarliara $Mode"
if ($modeReply -notmatch "Skycar Liara mode=$Mode") { throw $modeReply }
try {
    $cue = Ask @(
        'mevr instances Engine.SeqAct_Gate Spectre_Car.Dialog.SeqAct_Gate_1',
        'mevr activate 0 1',
        "mevr instances SFXGame.BioSeqAct_PMExecuteTransition Spectre_Car.Dialog.BioSeqAct_PMExecuteTransition_$Transition",
        'mevr activate 0 0'
    )
    if ($cue -notmatch "BioSeqAct_PMExecuteTransition_$Transition\.ForceActivateInput\(0\) called true") {
        throw "Chase transition $Transition did not fire."
    }
    $cue
    if ($Interrupt) {
        $before = Ask 'mevr skycarliara status'
        for ($i = 0; $i -lt 4 -and $before -notmatch 'line=FXA_'; $i++) {
            $before = Ask 'mevr skycarliara status'
        }
        if ($before -notmatch 'line=FXA_') { throw 'No active line to interrupt. Replay the cue in the loaded taxi.' }
        $before
        $interruption = Ask @(
            'mevr instances SFXGame.BioSeqAct_InterruptAmbientConversation Spectre_Car.Dialog.BioSeqAct_InterruptAmbientConversation_1',
            'mevr activate 0 0'
        )
        if ($interruption -notmatch 'BioSeqAct_InterruptAmbientConversation_1\.ForceActivateInput\(0\) called true') {
            throw 'The stock interruption did not fire.'
        }
        $interruption
    }
    $samples = @(1..7 | ForEach-Object { Ask 'mevr skycarliara status' })
    $samples
    # A short line or an early interrupt can fall between console polls. The counter resets on
    # mode selection and only advances while the facial layer is active or releasing.
    if ($Mode -eq 'pawn' -and @($samples | Where-Object { $_ -match 'faceWrites=[1-9]' }).Count -eq 0) {
        throw 'The replay did not observe a native speaking pose reaching the taxi passenger.'
    }
} finally {
    Ask 'mevr skycarliara auto' | Out-Null
}
"Cue report: $out"

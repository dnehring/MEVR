# SPDX-License-Identifier: MIT
# Deploys the built plugin into the game's ASI folder.
#
# Hot-reload builds (MEVR_HOT_RELOAD=ON, the default): copies the small host ASI and writes
# <GAME>MEVR.modpath pointing at build/<Config>/<GAME>MEVR_mod.dll. From then on, every
# `cmake --build` is picked up by the running game within about a second; redeploy only when
# the host itself changes (that needs the game closed, since the loaded ASI is locked).
# Monolithic builds: copies the single ASI.
#
# Requires an ASI loader: our own bink2w64.dll (src/loader, installed by MEVR-Setup) or ME3Tweaks' LEBinkProxy
# (installed by ME3Tweaks Mod Manager). Both keep the game's own DLL as bink2w64_original.dll.
param(
    [ValidateSet('LE1', 'LE2', 'LE3')] [string]$Game = 'LE1',
    [ValidateSet('Release', 'Debug', 'RelWithDebInfo')] [string]$Config = 'Release',
    [string]$BuildDir = (Join-Path $PSScriptRoot '..\build'),
    [string]$GameRoot,
    # Removes everything this script deploys instead.
    [switch]$Remove,
    # Deploys although another session holds the game folder (tools/game-slot.ps1 passes it for its own deploy).
    [switch]$IgnoreSlot,
    # Who deploys, matched against the deploy claim (tools/deploy-claim.ps1); defaults to $env:MEVR_DEPLOY_HOLDER.
    [string]$Holder = $env:MEVR_DEPLOY_HOLDER
)

$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\common.ps1"

# The deploy claim (tools/deploy-claim.ps1): one agent owns deploying while several work. A runner holding the run lock
# deploys its own build and restores it after, so the lock lets it through; the game slot's own deploy does too.
$claimFile = Join-Path $env:LOCALAPPDATA 'MEVR\deploy-owner.json'
$runLock = Join-Path $env:LOCALAPPDATA 'MEVR\game-run.lock'
if (-not $IgnoreSlot -and (Test-Path -LiteralPath $claimFile) -and -not (Test-Path -LiteralPath $runLock)) {
    $claim = Get-Content -LiteralPath $claimFile -Raw | ConvertFrom-Json
    if ($claim.holder -ne $Holder) {
        throw "Deploys are claimed by '$($claim.holder)' since $($claim.since) (tools/deploy-claim.ps1 -Status): commit to main and hand that holder your hashes, or deploy as the holder with -Holder '$($claim.holder)' / `$env:MEVR_DEPLOY_HOLDER."
    }
}

# The game slot (tools/game-slot.ps1): a session that borrowed the game folder puts every file back as it was when it
# returns it, so a deploy in between would be undone without a word.
$slotLock = Join-Path $env:LOCALAPPDATA 'MEVR\game-slot\lock.json'
if (-not $IgnoreSlot -and (Test-Path -LiteralPath $slotLock)) {
    $slot = Get-Content -LiteralPath $slotLock -Raw | ConvertFrom-Json
    throw "The game folder is held by '$($slot.holder)' since $($slot.since) (tools/game-slot.ps1 status): its return puts every file back, this deploy included. Wait for the return, or -IgnoreSlot."
}

if (-not $GameRoot) { $GameRoot = (Find-MELEInstall).Root }
$bin = Get-MELEBinDir $GameRoot $Game
$asiDir = Join-Path $bin 'ASI'
$name = "${Game}MEVR"
$modPathFile = Join-Path $asiDir "$name.modpath"

if ($Remove) {
    foreach ($p in (Join-Path $asiDir "$name.asi"), (Join-Path $asiDir "$name.pdb"), $modPathFile) {
        if (Test-Path $p) { Remove-Item $p -Confirm:$false; Write-Output "Removed $p" }
    }
    $fontsDir = Join-Path $asiDir 'fonts'
    if (Test-Path $fontsDir) { Remove-Item $fontsDir -Recurse -Confirm:$false; Write-Output "Removed $fontsDir" }
    $menuDir = Join-Path $asiDir 'menu'
    if (Test-Path $menuDir) { Remove-Item $menuDir -Recurse -Confirm:$false; Write-Output "Removed $menuDir" }
    $setupCopy = Join-Path $asiDir 'MEVR-Setup.exe'
    if (Test-Path $setupCopy) { Remove-Item $setupCopy -Confirm:$false; Write-Output "Removed $setupCopy" }
    return
}

if (-not (Test-Path (Join-Path $bin 'bink2w64_original.dll'))) {
    throw "ASI loader not installed in $bin. Install it first: MEVR-Setup (our loader) or ME3Tweaks Mod Manager (LEBinkProxy)."
}

$BuildDir = (Resolve-Path $BuildDir).Path
$hotReload = [bool](Select-String -Path (Join-Path $BuildDir 'CMakeCache.txt') -Pattern '^MEVR_HOT_RELOAD:BOOL=ON' -Quiet)
$out = Join-Path $BuildDir $Config
$asi = Join-Path $out "$name.asi"
if (-not (Test-Path $asi)) { throw "Not built: $asi (run: cmake --build build --config $Config --target MEVR-$Game)" }
New-Item -ItemType Directory -Force $asiDir | Out-Null

# Copy the host only when it changed; a running game holds the old one open.
$deployedAsi = Join-Path $asiDir "$name.asi"
$same = (Test-Path $deployedAsi) -and ((Get-FileHash $asi).Hash -eq (Get-FileHash $deployedAsi).Hash)
if ($same) {
    Write-Output "$name.asi unchanged"
} else {
    try {
        Copy-Item $asi $asiDir -Force
        $pdb = Join-Path $out "$name.pdb"
        if (Test-Path $pdb) { Copy-Item $pdb $asiDir -Force }
        Write-Output "Deployed $name.asi ($Config, $(if ($hotReload) { 'hot-reload host' } else { 'monolithic' }))"
    } catch {
        throw "Couldn't replace $deployedAsi; quit the game first (the host ASI is locked while it runs)."
    }
}

if ($hotReload) {
    $mod = Join-Path $out "${name}_mod.dll"
    [IO.File]::WriteAllText($modPathFile, $mod)
    Write-Output "Hot reload: $name.modpath -> $mod"
    # Without the .modpath the host loads ASI\<GAME>MEVR_mod.dll, so that copy must match the host too: on 2026-11-17 a
    # Nov 9 mod left there ran under a new host once the .modpath had gone (Thespian and the voice orders off, sizes unequal).
    $asiMod = Join-Path $asiDir "${name}_mod.dll"
    try {
        Copy-Item $mod $asiMod -Force
        $modPdb = [IO.Path]::ChangeExtension($mod, '.pdb')
        if (Test-Path $modPdb) { Copy-Item $modPdb ([IO.Path]::ChangeExtension($asiMod, '.pdb')) -Force }
        Write-Output "Mod fallback: $asiMod (the same build)"
    } catch {
        Write-Warning "Couldn't refresh $asiMod (locked while the game runs?): without the .modpath the host would load that older copy"
    }
} elseif (Test-Path $modPathFile) {
    Remove-Item $modPathFile -Confirm:$false
}

# The calibration panel's fonts (Rajdhani, Titillium Web: SIL OFL 1.1, third_party/fonts), with their
# licences, into ASI\fonts, where src/plugin/Calibration looks; without them it falls back to Bahnschrift.
$fontsDir = Join-Path $asiDir 'fonts'
New-Item -ItemType Directory -Force $fontsDir | Out-Null
Copy-Item (Join-Path $PSScriptRoot '..\third_party\fonts\*') $fontsDir -Force
Write-Output "Fonts: $fontsDir"
# Our VR main menu's document and styles (assets/menu: RmlUi .rml/.rcss, research/28), next to the fonts. The menu
# reloads them within a second of a change; [Menu] assets in <GAME>MEVR.ini can point at the repo's folder instead.
$menuDir = Join-Path $asiDir 'menu'
New-Item -ItemType Directory -Force $menuDir | Out-Null
Copy-Item (Join-Path $PSScriptRoot '..\assets\menu\*') $menuDir -Recurse -Force  # lang\: the language catalogs (docs/systems/localization.md)
Write-Output "Menu: $menuDir"
# The voice orders (research/54): MEVR-Voice.dll with ONNX Runtime next to it in ASI\voice, and the recognizer's models
# (models/voice/<size>-streaming-en, from tools/fetch-voice.ps1) in ASI\voice\models. The host loads the DLL at attach,
# so this part needs the game closed too. Skipped when the DLL wasn't built (no external/moonshine-voice).
$voiceDll = Join-Path $out 'MEVR-Voice.dll'
if (Test-Path $voiceDll) {
    $voiceDir = Join-Path $asiDir 'voice'
    New-Item -ItemType Directory -Force $voiceDir | Out-Null
    try {
        Copy-Item $voiceDll $voiceDir -Force
        Copy-Item (Join-Path $out 'onnxruntime.dll') $voiceDir -Force
        $voicePdb = Join-Path $out 'MEVR-Voice.pdb'
        if (Test-Path $voicePdb) { Copy-Item $voicePdb $voiceDir -Force }
        Write-Output "Voice: $voiceDir"
    } catch {
        Write-Warning "Couldn't copy MEVR-Voice.dll into ASI\voice (is the game running?): the loaded one stays"
    }
    $modelsSrc = Join-Path $PSScriptRoot '..\models\voice'
    if (Test-Path $modelsSrc) {
        $modelsDir = Join-Path $voiceDir 'models'
        foreach ($size in Get-ChildItem $modelsSrc -Directory | Where-Object { $_.Name -ne 'llm' }) {
            $dst = Join-Path $modelsDir $size.Name
            New-Item -ItemType Directory -Force $dst | Out-Null
            foreach ($f in Get-ChildItem $size.FullName -File) {
                $to = Join-Path $dst $f.Name
                if (-not (Test-Path $to) -or (Get-Item $to).Length -ne $f.Length) { Copy-Item $f.FullName $to -Force }
            }
        }
        Write-Output "Voice models: $modelsDir ($((Get-ChildItem $modelsSrc -Directory).Name -join ', '))"
    } else {
        Write-Output "Voice models: none in $modelsSrc (tools/fetch-voice.ps1 fetches them); voice stays off"
    }
    # The model tier (research/54): llama.cpp's shared build (external/llama-cpp, tools/fetch-voice.ps1 -Llm) and the GGUF
    # (models/voice/llm) into ASI\voice\llm, where plugin/VoiceModel looks. Skipped without them (the model tier stays off).
    $llamaSrc = Join-Path $PSScriptRoot '..\external\llama-cpp'
    $ggufSrc = Join-Path $PSScriptRoot '..\models\voice\llm'
    if ((Test-Path (Join-Path $llamaSrc 'llama.dll')) -and (Test-Path $ggufSrc)) {
        $llmDir = Join-Path $voiceDir 'llm'
        New-Item -ItemType Directory -Force $llmDir | Out-Null
        try {
            foreach ($f in Get-ChildItem $llamaSrc -File -Filter '*.dll') {
                $to = Join-Path $llmDir $f.Name
                if (-not (Test-Path $to) -or (Get-Item $to).Length -ne $f.Length) { Copy-Item $f.FullName $to -Force }
            }
            foreach ($f in Get-ChildItem $ggufSrc -File -Filter '*.gguf') {
                $to = Join-Path $llmDir $f.Name
                if (-not (Test-Path $to) -or (Get-Item $to).Length -ne $f.Length) { Copy-Item $f.FullName $to -Force }
            }
            Write-Output "Voice model tier: $llmDir ($((Get-ChildItem $ggufSrc -Filter '*.gguf').Name -join ', '))"
        } catch {
            Write-Warning "Couldn't copy the model tier into ASI\voice\llm (is the game running?): the loaded one stays"
        }
    }
}
# OpenAL Soft (research/69 "Real 3D audio"): soft_oal.dll and its licence texts in ASI\audio, where the host loads it at
# attach and points the game's OpenAL imports at it (plugin/OpenAlSoft; [Audio] spatial). Built by
# tools/fetch-openal-soft.ps1 into external\openal-soft; without it the game keeps its own OpenAL. The game must be closed.
if ($Game -eq 'LE1') {
    $softSrc = Join-Path $PSScriptRoot '..\external\openal-soft'
    if (Test-Path (Join-Path $softSrc 'soft_oal.dll')) {
        $audioDir = Join-Path $asiDir 'audio'
        New-Item -ItemType Directory -Force $audioDir | Out-Null
        try {
            foreach ($f in 'soft_oal.dll', 'soft_oal.pdb', 'COPYING', 'LICENSE-pffft', 'BSD-3Clause', 'README.md') {
                $from = Join-Path $softSrc $f
                if (Test-Path $from) { Copy-Item $from $audioDir -Force }
            }
            Write-Output "OpenAL Soft: $audioDir ($((Get-Content (Join-Path $softSrc 'VERSION.txt') -ErrorAction SilentlyContinue)))"
        } catch {
            Write-Warning "Couldn't copy OpenAL Soft into ASI\audio (is the game running?): the loaded one stays"
        }
    } else {
        Write-Output "OpenAL Soft: not built (tools/fetch-openal-soft.ps1); the game keeps its own OpenAL"
    }
}
# MEVR Setup next to the ASI, as the players' install puts it: the in-game Diagnostics > Report a problem (and the
# menu's Optional content) start ASI\MEVR-Setup.exe. Skipped while it runs (it holds its own exe open).
$setupExe = Join-Path $out 'MEVR-Setup.exe'
if (Test-Path $setupExe) {
    try {
        Copy-Item $setupExe $asiDir -Force
        Write-Output "Setup: $(Join-Path $asiDir 'MEVR-Setup.exe')"
    } catch {
        Write-Warning "Couldn't copy MEVR-Setup.exe into ASI (is it running?): the in-game Report button leaves a request instead"
    }
}
# LE1 runs Halcyon's renderer, which reads MELEVR.ini next to our ASI. Install what its release
# package ships (reference/MassEffect1-VR/release/MELEVR.ini): the mode and resolutions only, so
# every other setting is Halcyon's tuned code default. Not src/halcyon/le1/runtime/MELEVR.ini: that
# older starting file pins stale values over the tuned ones (eye separation 0.8 instead of 3.4,
# which makes the world look four times too big; eye swap; VR conversations and cutscenes off).
# Our changes: the first-run welcome marked seen (it opens the menu, which blocks all game input);
# the menu on backslash (220), as many keyboards have no Insert; no F-key profile hotkeys (game
# keys); first person on; no head aim (combatHeadAim, makoHeadAim: the hand aims, through our arm
# IK; the head still drives the view). The resolution comes from tools/vr-game-settings.ps1.
if ($Game -eq 'LE1') {
    $ini = Join-Path $asiDir 'MELEVR.ini'
    if (-not (Test-Path $ini)) {
        # Halcyon keeps every setting per profile slot (Default, Custom 1-3), the menu key included,
        # and a slot missing from the file loads as its code defaults (Insert, head aim on, third
        # person). So all four slots get the same block.
        $slot = @(
            'vrMode = 2',
            'sfr2ResX = 4096', 'sfr2ResY = 4250',
            'monoResX = 3840', 'monoResY = 2160',
            'aerResX = 3072', 'aerResY = 3072',
            'dibrResX = 3072', 'dibrResY = 3072',
            'expectedResX = 0', 'expectedResY = 0',
            'firstRunDone = 1',
            'menuKey = 220',
            'fpEnabled = 1',
            'combatHeadAim = 0', 'makoHeadAim = 0',
            # research/16: presenting the desktop mirror every frame costs a lot while focused, and
            # depth pop (P) costs about 30% while on.
            'mirrorPresentEvery = 2', 'depthPopKeyEnabled = 0',
            # research/30: life-size stereo (each eye from its real place, no convergence shift).
            'sfr2Metric = 1',
            # The owner's own profile, the defaults since 2026-11-05 (src/install/Ini.cpp HalcyonReleaseIni): the stick
            # doesn't tilt the view, the view framed 7.8 cm right and 8.2 cm down, the flat screen's dolly at 0.674 m.
            'decoupledPitch = 1',
            'cameraOffsetEnabled = 1', 'cameraOffsetRight = 0.078', 'cameraOffsetUp = -0.082',
            'screenDistanceEnabled = 1', 'flatScreenDistance = 0.674', ''
        )
        $lines = @('; MELE VR config - written by the in-headset menu.', '',
            '[active]', 'profile=Default', '',
            '[hotkeys]', 'enabled=0', 'profile0=112', 'profile1=113', 'profile2=114', 'profile3=115', '')
        foreach ($name in 'Default', 'Custom 1', 'Custom 2', 'Custom 3') { $lines += @("[profile:$name]") + $slot }
        [IO.File]::WriteAllText($ini, ($lines -join "`r`n"))
        Write-Output "Installed Halcyon's release MELEVR.ini (its tuned defaults; welcome seen, menu on backslash)"
    }
    # Every deploy, since Halcyon rewrites the file, in every profile slot: the menu on backslash
    # (Insert is Halcyon's default, and many keyboards lack it) and no head aim. Its F1-F4 profile
    # hotkeys are game keys, so they're off. Everything else in a slot is the user's.
    $text = [IO.File]::ReadAllText($ini)
    $fixed = [regex]::Replace($text, '(?ms)(^\[hotkeys\]\r?\n(?:(?!^\[).)*?^enabled=)1', '${1}0')
    $fixed = $fixed -replace '(?m)^menuKey = \d+', 'menuKey = 220'
    $fixed = $fixed -replace '(?m)^combatHeadAim = 1', 'combatHeadAim = 0'
    $fixed = $fixed -replace '(?m)^makoHeadAim = 1', 'makoHeadAim = 0'
    # The HUD panel's old default swing-round (50 degrees, until 2026-10-21) becomes the new 70, the
    # same rule as the world-locked panels (panelFollowDeg). Any other value is the user's.
    $fixed = $fixed -replace '(?m)^hudPanelFollowDeg = 50\.0\b', 'hudPanelFollowDeg = 70.0'
    # Life-size stereo (research/30) on in every profile slot that doesn't have the key yet: added once, after
    # the slot's header. A slot the player has switched it off in keeps its 0.
    $fixed = [regex]::Replace($fixed, '(?ms)^(\[profile:[^\]\r\n]*\])(\r?\n)((?:(?!^\[).)*)', {
        param($m)
        if ($m.Groups[3].Value -match '(?m)^sfr2Metric\s*=') { return $m.Value }
        return $m.Groups[1].Value + $m.Groups[2].Value + 'sfr2Metric = 1' + $m.Groups[2].Value + $m.Groups[3].Value
    })
    if ($fixed -ne $text) {
        [IO.File]::WriteAllText($ini, $fixed)
        Write-Output "MELEVR.ini: every profile slot on backslash with head aim off and life-size stereo set; F-key profile hotkeys off"
    }
}
# LE2 runs Halcyon's ME2 renderer (src/halcyon/le2), which reads MELE2VR.ini next to MassEffect2.exe. Without one its code
# defaults leave first person off and render the eyes at the desktop's shape (research/le2-renderer-integration.md "The
# first run on the fake headset"), so install what upstream ships once (its release/ and runtime/ files are identical at
# 4784e90): the per-camera first-person table and RenderW/RenderH 4096x2304, which Halcyon writes into GamerSettings.ini
# at attach (tools/vr-game-settings.ps1 -Game LE2 makes the window borderless, else the height is capped). The rest of the
# MEVR baseline is pinned in code (me2_menu.cpp ApplyMevrBaseline). A file already there is the player's: left alone.
if ($Game -eq 'LE2') {
    $ini2 = Join-Path $bin 'MELE2VR.ini'
    if (-not (Test-Path $ini2)) {
        Copy-Item (Join-Path $PSScriptRoot '..\src\halcyon\le2\runtime\MELE2VR.ini') $ini2
        Write-Output "Installed Halcyon's ME2 MELE2VR.ini (upstream's, next to MassEffect2.exe)"
    }
}
# LE3 runs Halcyon's ME3 renderer (src/halcyon/le3), which reads MELE3VR.ini next to MassEffect3.exe. Install ours once
# (src/halcyon/le3/runtime/MELE3VR.ini: the runner's renderer preview without its diagnostics): stereo, head look, no head
# aim, 3072x2216 and each eye's own frustum (the owner's answer to docs/trilogy-plan.md question 17), which Halcyon writes
# into GamerSettings.ini (tools/vr-game-settings.ps1 -Game LE3 writes the same size and the borderless window it needs).
# The rest of the MEVR baseline is pinned in code (me2_menu.cpp ApplyMevrBaseline). A file already there is left alone.
if ($Game -eq 'LE3') {
    $ini3 = Join-Path $bin 'MELE3VR.ini'
    if (-not (Test-Path $ini3)) {
        Copy-Item (Join-Path $PSScriptRoot '..\src\halcyon\le3\runtime\MELE3VR.ini') $ini3
        Write-Output "Installed ME3's MELE3VR.ini (src/halcyon/le3/runtime: 3072x2216, each eye's own frustum; next to MassEffect3.exe)"
    }
}
Write-Output "Log: $(Join-Path $bin "Logs\$name.log")"

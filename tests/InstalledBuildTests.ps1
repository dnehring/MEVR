# SPDX-License-Identifier: MIT
# tools/installed-build.ps1 on a made-up ASI folder (ctest mevr-installed-build): what a test run's deploy replaces, adds and
# removes is put back, the inis, the voice models and the installer's folders are left alone, a second restore does nothing.
$ErrorActionPreference = 'Stop'
# CTest started from PowerShell 7 (CI's pwsh steps) hands Windows PowerShell 5 its PSModulePath: Get-FileHash, a script
# function of the Utility module, then doesn't autoload. Import this process's own module; never change the module paths.
Import-Module "$PSHOME\Modules\Microsoft.PowerShell.Utility\Microsoft.PowerShell.Utility.psd1" -ErrorAction Stop
. (Join-Path (Split-Path -Parent $PSScriptRoot) 'tools\installed-build.ps1')
$root = Join-Path $env:TEMP ("mevr-tests-$PID\installed-build")
if (Test-Path -LiteralPath $root) { Remove-Item -Recurse -Force -LiteralPath $root }
$asi = Join-Path $root 'ASI'; $kept = Join-Path $root 'kept'; $aside = Join-Path $root 'aside'
function Put([string]$rel, [string]$text) { $p = Join-Path $asi $rel; New-Item -ItemType Directory -Force (Split-Path $p) | Out-Null; [IO.File]::WriteAllText($p, $text) }
function Text([string]$rel) { $p = Join-Path $asi $rel; if (Test-Path -LiteralPath $p) { [IO.File]::ReadAllText($p) } else { '<none>' } }
$fail = 0
function Check([bool]$ok, [string]$what) { if ($ok) { "ok   $what" } else { "FAIL $what"; $script:fail++ } }

# The owner's install.
Put 'LE1MEVR.asi' 'old host'; Put 'LE1MEVR.pdb' 'old pdb'; Put 'LE1MEVR.modpath' 'old modpath'; Put 'LE1MEVR.ini' 'old ini'
Put 'MELEVR.ini.mevr_old' 'old ini copy'; Put 'menu\main.rml' 'old menu'; Put 'voice\MEVR-Voice.dll' 'old voice'
Put 'voice\models\tiny\m.bin' 'model'; Put 'MEVR-backup\x.pcc' 'installer backup'; Put 'cockpit\c.pcc' 'cockpit'
$n = Save-InstalledBuild -AsiDir $asi -Kept $kept
Check ($n -eq 5) "kept 5 files (got $n): the host, its PDB, the .modpath, the menu, the voice DLL"

# The deploy replaces, adds and removes; the run writes an ini; the voice model changes size; the installer's folders stay.
Put 'LE1MEVR.asi' 'lane host'; Put 'LE1MEVR.pdb' 'lane pdb'; Remove-Item (Join-Path $asi 'LE1MEVR.modpath')
Put 'LE1MEVR_mod.dll' 'lane mod'; Put 'menu\new.rcss' 'lane style'; Put 'menu\main.rml' 'lane menu'; Put 'LE1MEVR.ini' 'run ini'
Put 'voice\models\tiny\m.bin' 'model2'
$line = Restore-InstalledBuild -AsiDir $asi -Kept $kept -Aside $aside
Check ((Text 'LE1MEVR.asi') -eq 'old host') 'the host put back'
Check ((Text 'LE1MEVR.pdb') -eq 'old pdb') 'its PDB put back'
Check ((Text 'LE1MEVR.modpath') -eq 'old modpath') 'the removed .modpath put back'
Check ((Text 'menu\main.rml') -eq 'old menu') 'the menu put back'
Check ((Text 'voice\MEVR-Voice.dll') -eq 'old voice') 'the voice DLL unchanged'
Check ((Text 'LE1MEVR_mod.dll') -eq '<none>') 'the added mod DLL moved out'
Check ([IO.File]::ReadAllText((Join-Path $aside 'LE1MEVR_mod.dll')) -eq 'lane mod') 'the added mod DLL kept aside'
Check ((Text 'menu\new.rcss') -eq '<none>') 'the added style moved out'
Check ((Text 'LE1MEVR.ini') -eq 'run ini') 'the ini left to the session'
Check ((Text 'voice\models\tiny\m.bin') -eq 'model2') 'the voice model untouched'
Check ((Text 'MEVR-backup\x.pcc') -eq 'installer backup') "the installer's backup untouched"
Check ((Text 'cockpit\c.pcc') -eq 'cockpit') 'the cockpit untouched'
Check ($line -match '4 files put back' -and $line -match '2 added') "the log line's counts ($line)"

# A second restore changes nothing; a session that deployed nothing kept nothing.
$again = Restore-InstalledBuild -AsiDir $asi -Kept $kept -Aside $aside
Check ($again -match '0 files put back' -and $again -match '0 added') "a second restore does nothing ($again)"
Check ((Restore-InstalledBuild -AsiDir $asi -Kept (Join-Path $root 'none') -Aside $aside) -match 'nothing kept') 'no deploy, nothing kept'

Remove-Item -Recurse -Force -LiteralPath (Split-Path -Parent $root)
if ($fail) { "FAILED: $fail"; exit 1 }
'all passed'
exit 0

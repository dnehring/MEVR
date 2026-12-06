# SPDX-License-Identifier: MIT
# Every PowerShell script in the repository parses (ctest mevr-ps1-parse). Two parse errors reached main in one night
# (2026-12-05: "$BuildDir:" read as a drive-qualified variable inside a string; research/119), each found only when the
# script ran in the game. The parser is Windows PowerShell 5.1's, the one the tools run under.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\check-ps1-parse.ps1 [-Root <repo>]
param([string]$Root = (Split-Path $PSScriptRoot -Parent))
$ErrorActionPreference = 'Stop'
$files = & git -C $Root ls-files -- '*.ps1' '*.psm1'
if ($LASTEXITCODE -ne 0) { Write-Host 'git ls-files failed'; exit 2 }
$bad = 0
foreach ($rel in $files) {
    $path = Join-Path $Root $rel
    if (-not (Test-Path $path)) { continue }   # deleted in the working copy
    $tokens = $null; $errors = $null
    [void][System.Management.Automation.Language.Parser]::ParseFile($path, [ref]$tokens, [ref]$errors)
    foreach ($e in $errors) {
        $bad++
        Write-Host ("{0}:{1}:{2}: {3}" -f $rel, $e.Extent.StartLineNumber, $e.Extent.StartColumnNumber, $e.Message)
    }
}
if ($bad) { Write-Host "$bad parse errors in $(@($files).Count) scripts"; exit 1 }
Write-Host "$(@($files).Count) scripts parse"
exit 0

# SPDX-License-Identifier: MIT
param(
    [Parameter(Mandatory, Position=0)] [ValidateSet('Apply','Restore','Status')] [string]$Action,
    [Parameter(Mandatory)] [string]$GameRoot,
    [Parameter(Mandatory)] [string]$Backup,
    [string]$StudyRoot,
    [ValidateSet('LE1','LE2','LE3')] [string[]]$TargetGame = @('LE1','LE2','LE3')
)
$ErrorActionPreference = 'Stop'
$game = (Resolve-Path -LiteralPath $GameRoot).Path
$backupRoot = [IO.Path]::GetFullPath($Backup)
$receiptPath = Join-Path $backupRoot 'liara-75-install.json'
$runLock = Join-Path $PSScriptRoot '../le2-halcyon-run/run-lock.ps1'

function LocalPath([string]$Root, [string]$Relative) {
    $path = [IO.Path]::GetFullPath((Join-Path $Root $Relative))
    $prefix = $Root.TrimEnd([char]92, [char]47) + [IO.Path]::DirectorySeparatorChar
    if (!$path.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Path escaped its root: $Relative"
    }
    $path
}

function FileHash([string]$Path) {
    if (!(Test-Path -LiteralPath $Path -PathType Leaf)) { throw "Missing file: $Path" }
    (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

function RequireHash([string]$Path, [string]$Expected) {
    if ((FileHash $Path) -cne $Expected) { throw "Unexpected contents: $Path" }
}

function ReplaceFile([string]$Source, [string]$Destination, [string]$Expected) {
    $temporary = "$Destination.liara75-$([guid]::NewGuid().ToString('N')).tmp"
    try {
        [IO.File]::Copy($Source, $temporary)
        RequireHash $temporary $Expected
        [IO.File]::Replace($temporary, $Destination, [NullString]::Value)
    } finally {
        [IO.File]::Delete($temporary)
    }
}

function BuildPlan {
    if (!$StudyRoot) { throw 'Apply needs the directory containing the selected Liara studies' }
    $study = (Resolve-Path -LiteralPath $StudyRoot).Path
    foreach ($profile in $TargetGame | Select-Object -Unique) {
        $number = $profile.Substring(2)
        $preview = LocalPath $study "liara-le$number/liara-75"
        $manifest = Get-Content -LiteralPath (Join-Path $preview 'manifest.json') -Raw | ConvertFrom-Json
        if ($manifest.game -cne "LE$number" -or !$manifest.preview_only -or !$manifest.packages.Count) {
            throw "Invalid LE$number preview manifest"
        }
        $seen = @{}
        foreach ($package in $manifest.packages) {
            foreach ($entry in @(
                @{ path=$package.package; original=$package.sha256; modified=$package.staged_sha256; staged=$package.staged_package },
                @{ path=$package.toc; original=$package.toc_sha256; modified=$package.staged_toc_sha256; staged=$package.staged_toc }
            )) {
                $relative = "Game/ME$number/BioGame/$($entry.path)"
                $staged = LocalPath $preview $entry.staged
                if ($old = $seen[$relative]) {
                    if ($old.original -cne $entry.original -or $old.modified -cne $entry.modified -or $old.staged -ine $staged) {
                        throw "Conflicting replacements for $relative"
                    }
                    continue
                }
                $items = [pscustomobject]@{ path=$relative; original=$entry.original; modified=$entry.modified; staged=$staged }
                $seen[$relative] = $items
                $items
            }
        }
    }
}

$held = $false
$holder = "liara-75-$PID"
try {
    if ($Action -ne 'Status') {
        if (Get-Process -Name MassEffect1,MassEffect2,MassEffect3 -ErrorAction SilentlyContinue) {
            throw 'Close Mass Effect before applying or restoring the texture preview'
        }
        & $runLock -Take -Holder $holder -Note "Liara texture preview $Action"
        $held = $true
        if (Get-Process -Name MassEffect1,MassEffect2,MassEffect3 -ErrorAction SilentlyContinue) {
            throw 'A Mass Effect game opened while acquiring the game lock'
        }
    }

    if (Test-Path -LiteralPath $receiptPath) {
        $receipt = Get-Content -LiteralPath $receiptPath -Raw | ConvertFrom-Json
        if ($receipt.install -ine $game -or $receipt.strength -ne 75) { throw 'Backup is for a different installation or preview' }
        $plan = @($receipt.files)
    } elseif ($Action -eq 'Apply') {
        $plan = @(BuildPlan)
        foreach ($entry in $plan) {
            RequireHash (LocalPath $game $entry.path) $entry.original
            RequireHash $entry.staged $entry.modified
        }
        foreach ($entry in $plan) {
            $saved = LocalPath $backupRoot $entry.path
            [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($saved)) | Out-Null
            if (![IO.File]::Exists($saved)) { [IO.File]::Copy((LocalPath $game $entry.path), $saved) }
            RequireHash $saved $entry.original
        }
        @{install=$game; strength=75; files=$plan} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $receiptPath -Encoding UTF8
    } else {
        throw "No Liara install receipt at $receiptPath"
    }
    if (!$plan.Count) { throw 'Empty Liara installation plan' }

    $states = @{}
    foreach ($entry in $plan) {
        $state = FileHash (LocalPath $game $entry.path)
        if ($state -cne $entry.original -and $state -cne $entry.modified) { throw "Installation file changed: $($entry.path)" }
        $states[$entry.path] = $state
        RequireHash (LocalPath $backupRoot $entry.path) $entry.original
        if ($Action -eq 'Apply') { RequireHash $entry.staged $entry.modified }
    }
    if ($Action -eq 'Status') {
        $modified = @($plan | Where-Object { $states[$_.path] -ceq $_.modified -and $_.modified -cne $_.original }).Count
        $changes = @($plan | Where-Object { $_.original -cne $_.modified }).Count
        Write-Output "$modified of $changes replacement files present"
        return
    }
    if ($Action -eq 'Restore') {
        foreach ($entry in $plan | Where-Object { $states[$_.path] -cne $_.original }) {
            $saved = LocalPath $backupRoot "replacement/$($entry.path)"
            [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($saved)) | Out-Null
            if (![IO.File]::Exists($saved)) { [IO.File]::Copy((LocalPath $game $entry.path), $saved) }
            RequireHash $saved $entry.modified
        }
    }

    $changed = [System.Collections.Generic.List[object]]::new()
    try {
        foreach ($entry in $plan) {
            $destination = LocalPath $game $entry.path
            $targetHash = if ($Action -eq 'Apply') { $entry.modified } else { $entry.original }
            if ($states[$entry.path] -ceq $targetHash) { continue }
            $source = if ($Action -eq 'Apply') { $entry.staged } else { LocalPath $backupRoot $entry.path }
            $undo = if ($Action -eq 'Apply') { LocalPath $backupRoot $entry.path } else { LocalPath $backupRoot "replacement/$($entry.path)" }
            RequireHash $undo $states[$entry.path]
            RequireHash $destination $states[$entry.path]
            ReplaceFile $source $destination $targetHash
            $changed.Add(@{ destination=$destination; source=$undo; hash=$states[$entry.path] })
            RequireHash $destination $targetHash
        }
    } catch {
        $changed.Reverse()
        foreach ($entry in $changed) { ReplaceFile $entry.source $entry.destination $entry.hash }
        throw
    }
    Write-Output "$Action complete. $($plan.Count) files verified. Receipt $receiptPath"
} finally {
    if ($held) { & $runLock -Release -Holder $holder }
}

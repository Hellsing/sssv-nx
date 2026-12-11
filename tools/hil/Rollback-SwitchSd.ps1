# Roll back the SSSVRecomp-NX HIL installation on the Switch SD card.
#
# Reads the manifest written by out/hil/install-sd.ps1, verifies the target
# volume, and either restores the backed-up original or removes the file that
# the installation added. Refuses to clobber content that changed after install.
#
# Default is a dry run: nothing is written unless -Apply is passed.

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Manifest,
    [string]$SdRoot = 'D:\',
    [switch]$Apply,
    [switch]$Force
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$DryRun = -not $Apply

if (-not (Test-Path -LiteralPath $Manifest)) { throw "manifest not found: $Manifest" }
$m = Get-Content -LiteralPath $Manifest -Raw | ConvertFrom-Json

if (-not $SdRoot.EndsWith('\')) { $SdRoot += '\' }
if (-not (Test-Path -LiteralPath $SdRoot)) { throw "SD root not found: $SdRoot" }
$vol = Get-CimInstance Win32_LogicalDisk -Filter "DeviceID='$($SdRoot.TrimEnd('\'))'"
if (-not $vol) { throw "no volume at $SdRoot" }
if (($m.PSObject.Properties.Name -contains 'volumeSerial') -and $m.volumeSerial -and $vol.VolumeSerialNumber -ne $m.volumeSerial) {
    throw "volume serial mismatch: manifest $($m.volumeSerial), current $($vol.VolumeSerialNumber). Refusing."
}
foreach ($marker in @('atmosphere\package3', 'HATS_VERSION.txt', 'bootloader\hekate_ipl.ini', 'switch')) {
    if (-not (Test-Path -LiteralPath (Join-Path $SdRoot $marker))) {
        throw "SD marker missing: $marker. Wrong volume?"
    }
}

$backupRoot = $null
if (($m.PSObject.Properties.Name -contains 'backupDir') -and $m.backupDir) {
    $backupRoot = [System.IO.Path]::GetFullPath($m.backupDir).TrimEnd('\') + '\'
}

function Resolve-SdPath([string]$relative) {
    if ($relative -match '\.\.' -or $relative.StartsWith('\') -or $relative.StartsWith('/')) {
        throw "unsafe relative path in manifest: $relative"
    }
    $full = [System.IO.Path]::GetFullPath((Join-Path $SdRoot $relative))
    $rootFull = [System.IO.Path]::GetFullPath($SdRoot).TrimEnd('\') + '\'
    if (-not $full.StartsWith($rootFull, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "path escapes SD root: $relative"
    }
    return $full
}

$plan = New-Object System.Collections.Generic.List[object]
$refusals = New-Object System.Collections.Generic.List[string]

foreach ($f in @($m.files)) {
    $rel = $f.relativeSdPath
    $dst = Resolve-SdPath $rel
    $exists = Test-Path -LiteralPath $dst
    $currentHash = if ($exists) { (Get-FileHash -LiteralPath $dst -Algorithm SHA256).Hash } else { $null }
    $expectedInstalled = $f.newSha256

    $modifiedSinceInstall = $exists -and $expectedInstalled -and ($currentHash -ne $expectedInstalled)

    if ($f.action -eq 'added') {
        if (-not $exists) {
            $plan.Add([pscustomobject]@{ Path = $rel; Action = 'skip-missing'; Detail = 'not present' })
            continue
        }
        if ($modifiedSinceInstall -and -not $Force) {
            $refusals.Add("$rel changed after install (expected $expectedInstalled, found $currentHash); use -Force to remove anyway")
            continue
        }
        $plan.Add([pscustomobject]@{ Path = $rel; Action = 'delete'; Detail = 'added by installation' })
        continue
    }

    # modified / unchanged: restore the backup
    if (-not $f.backupPath) {
        $refusals.Add("$rel has no backup path; cannot restore")
        continue
    }
    # A manifest is data: confine backupPath to the recorded backup root and
    # reject UNC paths so a tampered manifest cannot copy an arbitrary file.
    if (-not $backupRoot) {
        $refusals.Add("$rel has no backupDir in the manifest; refusing an unconfined restore")
        continue
    }
    if (($f.backupPath -like '\\*') -or ($f.backupPath -like '//*')) {
        $refusals.Add("$rel backup path is a UNC path; refusing")
        continue
    }
    $resolvedBackup = [System.IO.Path]::GetFullPath($f.backupPath)
    if ($backupRoot -and -not $resolvedBackup.StartsWith($backupRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
        $refusals.Add("$rel backup path escapes the recorded backup root; refusing")
        continue
    }
    if (-not (Test-Path -LiteralPath $resolvedBackup)) {
        $refusals.Add("$rel backup missing on host: $resolvedBackup")
        continue
    }
    $backupHash = (Get-FileHash -LiteralPath $resolvedBackup -Algorithm SHA256).Hash
    if ($f.oldSha256 -and $backupHash -ne $f.oldSha256) {
        $refusals.Add("$rel backup hash mismatch: $backupHash != $($f.oldSha256)")
        continue
    }
    if ($modifiedSinceInstall -and -not $Force) {
        $refusals.Add("$rel changed after install; refusing to restore over it (use -Force)")
        continue
    }
    $plan.Add([pscustomobject]@{ Path = $rel; Action = 'restore'; Detail = $resolvedBackup; OldSha256 = $f.oldSha256 })
}

Write-Host "mode: $(if ($DryRun) { 'DRY RUN (pass -Apply to execute)' } else { 'APPLY' })"
Write-Host "manifest: $Manifest"
Write-Host "volume: $($vol.DeviceID) $($vol.FileSystem) serial=$($vol.VolumeSerialNumber)"
Write-Host ''
foreach ($p in $plan) { Write-Host ("  {0,-14} {1}  ({2})" -f $p.Action, $p.Path, $p.Detail) }
if ($refusals.Count -gt 0) {
    Write-Host ''
    Write-Host 'REFUSALS:' -ForegroundColor Yellow
    foreach ($r in $refusals) { Write-Host "  ! $r" -ForegroundColor Yellow }
}

if ($DryRun) {
    Write-Host ''
    Write-Host "dry run complete: $($plan.Count) planned, $($refusals.Count) refused"
    if ($refusals.Count -gt 0) { exit 2 }
    exit 0
}

if ($refusals.Count -gt 0 -and -not $Force) {
    throw "refusing to apply while $($refusals.Count) item(s) are unsafe; resolve or pass -Force"
}

foreach ($p in $plan) {
    $dst = Resolve-SdPath $p.Path
    switch ($p.Action) {
        'delete' {
            Remove-Item -LiteralPath $dst -Force
            Write-Host "deleted  $($p.Path)"
        }
        'restore' {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $dst) | Out-Null
            Copy-Item -LiteralPath $p.Detail -Destination $dst -Force
            $restoredHash = (Get-FileHash -LiteralPath $dst -Algorithm SHA256).Hash
            if ($p.OldSha256 -and $restoredHash -ne $p.OldSha256) {
                throw "restored file hash mismatch for $($p.Path)"
            }
            Write-Host "restored $($p.Path)"
        }
        default { Write-Host "skipped  $($p.Path)" }
    }
}

# Deliberately do not remove directories: some of them may have pre-existed and
# are shared with unrelated homebrew. Leaving empty directories is harmless.
Write-Host 'rollback applied'

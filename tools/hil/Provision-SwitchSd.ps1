# One-time SD-card provisioning for SSSVRecomp-NX hardware-in-the-loop (HIL) setup.
# Authorized by the owner 2026-12-11. Idempotent-ish, fail-closed, logs every operation.
# Writes: SD-card files, a timestamped backup, and a machine-readable manifest under out/hil/.

[CmdletBinding()]
param(
    [string]$SdRoot = '',
    [string]$RepoRoot = '',
    [string]$ExpectedVolumeSerial = '',
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (-not $RepoRoot) {
    $RepoRoot = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
}

function Write-Step([string]$msg) { Write-Host "== $msg" }

# ---------------------------------------------------------------- guards
if (-not $SdRoot) { throw 'Pass -SdRoot (for example D:\). No default is assumed.' }
if (-not $ExpectedVolumeSerial) { throw 'Pass -ExpectedVolumeSerial. It is deliberately not committed; read it from Get-CimInstance Win32_LogicalDisk.' }
if (-not (Test-Path -LiteralPath $SdRoot)) { throw "SD root not found: $SdRoot" }
$vol = Get-CimInstance Win32_LogicalDisk -Filter "DeviceID='$($SdRoot.TrimEnd('\'))'"
if (-not $vol) { throw "No volume at $SdRoot" }
if ($vol.FileSystem -ne 'FAT32') { throw "Expected FAT32, found $($vol.FileSystem)" }
if ($vol.VolumeSerialNumber -ne $ExpectedVolumeSerial) {
    throw "Volume serial mismatch: expected $ExpectedVolumeSerial, found $($vol.VolumeSerialNumber). Refusing to write."
}
foreach ($marker in @('atmosphere\package3', 'HATS_VERSION.txt', 'bootloader\hekate_ipl.ini', 'switch')) {
    if (-not (Test-Path -LiteralPath (Join-Path $SdRoot $marker))) { throw "SD marker missing: $marker" }
}

function Resolve-SdPath([string]$relative) {
    if ($relative -match '\.\.' -or $relative.StartsWith('\') -or $relative.StartsWith('/')) {
        throw "Unsafe relative path: $relative"
    }
    $full = [System.IO.Path]::GetFullPath((Join-Path $SdRoot $relative))
    $rootFull = [System.IO.Path]::GetFullPath($SdRoot).TrimEnd('\') + '\'
    if (-not $full.StartsWith($rootFull, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "Path escapes SD root: $relative -> $full"
    }
    return $full
}

$timestamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$backupDir = Join-Path $RepoRoot "out\hil\sd-backups\$timestamp"
$manifestDir = Join-Path $RepoRoot 'out\hil\manifests'
$secretDir = Join-Path $env:LOCALAPPDATA 'sssvnx-hil'
$stagingDir = Join-Path $RepoRoot 'out\hil\staging'
New-Item -ItemType Directory -Force -Path $backupDir, $manifestDir, $secretDir | Out-Null

$manifest = [ordered]@{
    schemaVersion   = 1
    generatedUtc    = (Get-Date).ToUniversalTime().ToString('o')
    host            = $env:COMPUTERNAME
    sdRoot          = $SdRoot
    volumeSerial    = $vol.VolumeSerialNumber
    volumeLabel     = $vol.VolumeName
    fileSystem      = $vol.FileSystem
    totalBytes      = [int64]$vol.Size
    freeBytesBefore = [int64]$vol.FreeSpace
    backupDir       = $backupDir
    dryRun          = [bool]$DryRun
    files           = @()
}

function Record-File {
    param(
        [string]$Relative,
        [string]$Action,          # added | modified | unchanged
        [string]$Source,          # local source path or 'generated'
        [string]$Purpose,
        [string]$OldSha256,
        [string]$NewSha256,
        [string]$BackupPath
    )
    $manifest.files += [ordered]@{
        relativeSdPath = $Relative
        action         = $Action
        source         = $Source
        purpose        = $Purpose
        existedBefore  = ($Action -ne 'added')
        oldSha256      = $OldSha256
        newSha256      = $NewSha256
        backupPath     = $BackupPath
    }
}

function Backup-ExistingFile([string]$relative) {
    $src = Resolve-SdPath $relative
    if (-not (Test-Path -LiteralPath $src)) { return $null }
    $dst = Join-Path $backupDir $relative
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $dst) | Out-Null
    Copy-Item -LiteralPath $src -Destination $dst -Force
    if ((Get-FileHash -LiteralPath $src -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $dst -Algorithm SHA256).Hash) {
        throw "Backup verification failed for $relative"
    }
    return $dst
}

# ---------------------------------------------------------------- 1. system_settings.ini
Write-Step 'system_settings.ini: backup + enable_standalone_gdbstub'
$relSettings = 'atmosphere\config\system_settings.ini'
$settingsPath = Resolve-SdPath $relSettings
$settingsBytes = [System.IO.File]::ReadAllBytes($settingsPath)
$settingsText = [System.Text.Encoding]::UTF8.GetString($settingsBytes)   # no BOM, ASCII content
$oldSettingsHash = (Get-FileHash -LiteralPath $settingsPath -Algorithm SHA256).Hash
$settingsBackup = Backup-ExistingFile $relSettings

$gdbMatches = [regex]::Matches($settingsText, '(?m)^enable_standalone_gdbstub\s*=\s*(\S+)')
if ($gdbMatches.Count -gt 1) { throw 'duplicate enable_standalone_gdbstub entries; resolve manually' }
$hasGdb = ($gdbMatches.Count -eq 1 -and $gdbMatches[0].Groups[1].Value -eq 'u8!0x1')
if ($gdbMatches.Count -eq 1 -and -not $hasGdb) {
    throw "enable_standalone_gdbstub present with unexpected value '$($gdbMatches[0].Groups[1].Value)'; resolve manually"
}
$hasHtc = $settingsText -match '(?m)^enable_htc\s*=\s*u8!0x1'
if ($hasHtc) { throw 'enable_htc is enabled; standalone GDB stub requires htc disabled. Deferring.' }

$anchor = 'enable_external_bluetooth_db = u8!0x1'
$anchorCount = ([regex]::Matches($settingsText, [regex]::Escape($anchor))).Count
if ($anchorCount -ne 1) { throw "expected exactly one anchor line, found $anchorCount" }
$nl = if ($settingsText.Contains("`r`n")) { "`r`n" } else { "`n" }

if (-not $hasGdb) {
    $addition = @(
        '; Standalone GDB stub: select TCP transport (port 22225) instead of HTC.',
        '; Added by the SSSVRecomp-NX HIL setup. Requires enable_htc to remain disabled.',
        'enable_standalone_gdbstub = u8!0x1'
    ) -join $nl
    $newSettingsText = $settingsText.Replace($anchor, "$anchor$nl$addition")
    if ($newSettingsText -eq $settingsText) { throw 'system_settings.ini edit produced no change' }
    if (-not $DryRun) {
        [System.IO.File]::WriteAllBytes($settingsPath, [System.Text.Encoding]::UTF8.GetBytes($newSettingsText))
        $readBack = [System.Text.Encoding]::UTF8.GetString([System.IO.File]::ReadAllBytes($settingsPath))
        $active = ([regex]::Matches($readBack, '(?m)^enable_standalone_gdbstub\s*=\s*u8!0x1\s*$')).Count
        if ($active -ne 1) { throw "read-back assertion failed: $active active gdbstub entries" }
    }
} else {
    Write-Host '   (already present; no edit)'
}
$newSettingsHash = if ($DryRun) { $oldSettingsHash } else { (Get-FileHash -LiteralPath $settingsPath -Algorithm SHA256).Hash }
Record-File -Relative $relSettings -Action ($(if ($hasGdb) { 'unchanged' } else { 'modified' })) `
    -Source 'generated' -Purpose 'Atmosphere standalone GDB stub over TCP 22225' `
    -OldSha256 $oldSettingsHash -NewSha256 $newSettingsHash -BackupPath $settingsBackup

# ---------------------------------------------------------------- 2. sys-autopilot
Write-Step 'sys-autopilot 1.6.0: extract + install'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$apZipPath = Join-Path $stagingDir 'sys-autopilot-1.6.0.zip'
if (-not (Test-Path -LiteralPath $apZipPath)) { throw "Missing $apZipPath" }
$apZipHash = (Get-FileHash -LiteralPath $apZipPath -Algorithm SHA256).Hash
if ($apZipHash -ne 'F14CECB9E596557ADF15E981FE61BC86CFB61F1AFCEFC4F918F8903BCFDF9BCD') {
    throw "sys-autopilot zip hash mismatch: $apZipHash"
}
$apStage = Join-Path $stagingDir 'sys-autopilot-1.6.0'
if (Test-Path -LiteralPath $apStage) { Remove-Item -LiteralPath $apStage -Recurse -Force }
[System.IO.Compression.ZipFile]::ExtractToDirectory($apZipPath, $apStage)

# path-safety check on every extracted entry
$apStageFull = [System.IO.Path]::GetFullPath($apStage)
Get-ChildItem -LiteralPath $apStage -Recurse -File | ForEach-Object {
    $f = [System.IO.Path]::GetFullPath($_.FullName)
    if (-not $f.StartsWith($apStageFull, [System.StringComparison]::OrdinalIgnoreCase)) { throw "Unsafe archive entry: $f" }
}
Write-Host "   extracted $((Get-ChildItem -LiteralPath $apStage -Recurse -File).Count) files"

$apMap = @{
    'atmosphere/contents/4200000000004150/exefs.nsp'   = 'atmosphere\contents\4200000000004150\exefs.nsp'
    'atmosphere/contents/4200000000004150/flags/boot2.flag' = 'atmosphere\contents\4200000000004150\flags\boot2.flag'
}
foreach ($k in $apMap.Keys) {
    $src = Join-Path $apStage ($k -replace '/', '\')
    $rel = $apMap[$k]
    $dst = Resolve-SdPath $rel
    $backup = Backup-ExistingFile $rel
    $action = if ($backup) { 'modified' } else { 'added' }
    $oldHash = if ($backup) { (Get-FileHash -LiteralPath $backup -Algorithm SHA256).Hash } else { $null }
    if (-not $DryRun) {
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $dst) | Out-Null
        Copy-Item -LiteralPath $src -Destination $dst -Force
        $srcHash = (Get-FileHash -LiteralPath $src -Algorithm SHA256).Hash
        $dstHash = (Get-FileHash -LiteralPath $dst -Algorithm SHA256).Hash
        if ($srcHash -ne $dstHash) { throw "destination hash mismatch for $rel" }
        $newHash = $dstHash
    } else {
        $newHash = (Get-FileHash -LiteralPath $src -Algorithm SHA256).Hash
    }
    Record-File -Relative $rel -Action $action -Source 'sys-autopilot-1.6.0.zip' `
        -Purpose 'sys-autopilot sysmodule (MCP/REST control surface)' `
        -OldSha256 $oldHash -NewSha256 $newHash -BackupPath $backup
}

# ---------------------------------------------------------------- 3. sys-autopilot config.ini
Write-Step 'sys-autopilot config.ini: generate with random bearer token'
$tokenFile = Join-Path $secretDir 'sys-autopilot.token'
if (Test-Path -LiteralPath $tokenFile) {
    $token = (Get-Content -LiteralPath $tokenFile -Raw).Trim()
} else {
    $bytes = New-Object byte[] 32
    [System.Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($bytes)
    $token = ($bytes | ForEach-Object { $_.ToString('x2') }) -join ''
    Set-Content -LiteralPath $tokenFile -Value $token -NoNewline -Encoding ascii
    # Restrict the credential to the current user; it lives outside OneDrive on purpose.
    & icacls.exe $secretDir /inheritance:r /grant:r "$($env:USERNAME):(OI)(CI)F" | Out-Null
}
if ($token.Length -lt 32) { throw 'Bearer token too short' }

$relCfg = 'config\sys-autopilot\config.ini'
$cfgPath = Resolve-SdPath $relCfg
$cfgBackup = Backup-ExistingFile $relCfg
$cfgAction = if ($cfgBackup) { 'modified' } else { 'added' }
$oldCfgHash = if ($cfgBackup) { (Get-FileHash -LiteralPath $cfgBackup -Algorithm SHA256).Hash } else { $null }
$cfgText = @(
    '; sys-autopilot configuration (SSSVRecomp-NX HIL)',
    '; Auth: bearer token. The token is stored host-side in an ignored local file.',
    '; Plain HTTP on the LAN only: never expose this port to the Internet.',
    '',
    '[server]',
    'port = 4150',
    '',
    '; Stable, non-identifying mDNS name for the dev console.',
    'hostname = sssvnx-dev',
    '',
    "token = $token",
    'username =',
    'password =',
    '',
    '; Diagnostic log at sdmc:/config/sys-autopilot/log.txt',
    'log = true',
    ''
) -join "`r`n"
# Hard gate: an INI value split across lines would silently disable authentication.
if ($cfgText -notmatch '(?m)^token = [0-9a-f]{64}\r?$') { throw 'token line assertion failed' }
if ($cfgText -match '(?m)^[0-9a-f]{64}\r?$') { throw 'stray hash-only line in config.ini' }
if (-not $DryRun) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $cfgPath) | Out-Null
    [System.IO.File]::WriteAllBytes($cfgPath, [System.Text.Encoding]::UTF8.GetBytes($cfgText))
}
$newCfgHash = if ($DryRun) { $oldCfgHash } else { (Get-FileHash -LiteralPath $cfgPath -Algorithm SHA256).Hash }
Record-File -Relative $relCfg -Action $cfgAction -Source 'generated' `
    -Purpose 'sys-autopilot server: port 4150, bearer auth, mDNS hostname, logging' `
    -OldSha256 $oldCfgHash -NewSha256 $newCfgHash -BackupPath $cfgBackup

# ---------------------------------------------------------------- 4. project NROs
Write-Step 'project NROs: copy + verify'
$nroMap = @(
    @{ Src = (Join-Path $RepoRoot 'out\nvk-smoke\nvk-smoke.nro');     Rel = 'switch\sssvnx-nvk-smoke\nvk-smoke.nro'; Expect = '936C3CFBC745B1C1305B0F27DCCFACAE07B1C02AA2F867EAE6E996178CAA4BAD'; Purpose = 'NVK V01/V02 capability probe (frozen)' },
    @{ Src = (Join-Path $RepoRoot 'out\mem-probe\mem-probe.nro');    Rel = 'switch\sssvnx-mem-probe\mem-probe.nro'; Expect = '1BD755304C3FECF3EBFA09BC802A71BF323CA5B1D33FFF4D430E5B0CB21C4BD2'; Purpose = 'Runtime memory probe (frozen)' },
    @{ Src = (Join-Path $RepoRoot 'out\smoke\sssvnx-smoke.nro');     Rel = 'switch\sssvnx-smoke\sssvnx-smoke.nro'; Expect = 'DC28E3995940E570B8665834899C2CDCBE8000DF057EA05C6087D93F711F4CD1'; Purpose = 'M01 connection/input smoke test (frozen)' }
)
foreach ($n in $nroMap) {
    if (-not (Test-Path -LiteralPath $n.Src)) { throw "Missing source artifact: $($n.Src)" }
    $srcHash = (Get-FileHash -LiteralPath $n.Src -Algorithm SHA256).Hash
    if ($srcHash -ne $n.Expect) { throw "Source artifact hash mismatch: $($n.Src) = $srcHash" }
    $dst = Resolve-SdPath $n.Rel
    $backup = Backup-ExistingFile $n.Rel
    $action = if ($backup) { 'modified' } else { 'added' }
    $oldHash = if ($backup) { (Get-FileHash -LiteralPath $backup -Algorithm SHA256).Hash } else { $null }
    if (-not $DryRun) {
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $dst) | Out-Null
        Copy-Item -LiteralPath $n.Src -Destination $dst -Force
    }
    $newHash = if ($DryRun) { $srcHash } else { (Get-FileHash -LiteralPath $dst -Algorithm SHA256).Hash }
    if ($newHash -ne $n.Expect) { throw "Destination hash mismatch: $($n.Rel) = $newHash" }
    Record-File -Relative $n.Rel -Action $action -Source $n.Src -Purpose $n.Purpose `
        -OldSha256 $oldHash -NewSha256 $newHash -BackupPath $backup
}

# ---------------------------------------------------------------- 5. HIL fixture directory
Write-Step 'HIL fixture directory'
$relHil = 'switch\sssvnx-hil\README.TXT'
$hilPath = Resolve-SdPath $relHil
$hilBackup = Backup-ExistingFile $relHil
$hilAction = if ($hilBackup) { 'modified' } else { 'added' }
$oldHilHash = if ($hilBackup) { (Get-FileHash -LiteralPath $hilBackup -Algorithm SHA256).Hash } else { $null }
$hilText = @(
    'SSSVRecomp-NX hardware-in-the-loop workspace.',
    '',
    'Approved write scope for the HIL harness:',
    '  /switch/sssvnx-hil/            fixtures, run markers, request files',
    '  /switch/sssvnx-nvk-smoke/      frozen NVK V01/V02 probe',
    '  /switch/sssvnx-mem-probe/      frozen runtime memory probe',
    '  /switch/sssvnx-smoke/          frozen M01 smoke test',
    '',
    'Read-only diagnostics:',
    '  /SmokeTest-trace.log',
    '  /nvk-v01-caps.log',
    '  /mem_probe.log',
    '',
    'Do not place ROM data, extracted assets, credentials or saves here.',
    ''
) -join "`r`n"
if (-not $DryRun) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $hilPath) | Out-Null
    [System.IO.File]::WriteAllBytes($hilPath, [System.Text.Encoding]::UTF8.GetBytes($hilText))
}
$newHilHash = if ($DryRun) { $oldHilHash } else { (Get-FileHash -LiteralPath $hilPath -Algorithm SHA256).Hash }
Record-File -Relative $relHil -Action $hilAction -Source 'generated' `
    -Purpose 'HIL workspace marker and approved-path documentation' `
    -OldSha256 $oldHilHash -NewSha256 $newHilHash -BackupPath $hilBackup

# ---------------------------------------------------------------- 6. manifest
$manifest.freeBytesAfter = [int64](Get-CimInstance Win32_LogicalDisk -Filter "DeviceID='$($SdRoot.TrimEnd('\'))'").FreeSpace
$manifest.apkZipSha256 = $apZipHash
$manifestPath = Join-Path $manifestDir "$timestamp-install.json"
if (-not $DryRun) {
    $manifest.files = @($manifest.files)
    $json = $manifest | ConvertTo-Json -Depth 6
    # UTF-8 without BOM: a BOM breaks strict JSON readers.
    [System.IO.File]::WriteAllText($manifestPath, $json, [System.Text.UTF8Encoding]::new($false))
}
Write-Step "manifest: $manifestPath"
Write-Step "backup:   $backupDir"
Write-Host ("files recorded: {0}; modified: {1}; added: {2}" -f `
    $manifest.files.Count,
    (@($manifest.files | Where-Object { $_.action -eq 'modified' }).Count),
    (@($manifest.files | Where-Object { $_.action -eq 'added' }).Count))

# Provision the B01 candidate: install a resource-reduced sys-autopilot, rotate the
# bearer token, and enable auto-start. Prepared for a future SD-card session.
#
# Safety:
#   * verifies SD volume by serial and layout markers
#   * pins BOTH the candidate and the current image by SHA-256
#   * refuses to enable auto-start unless [server] really has credentials
#   * requires -RotateToken on apply, and rotates card + host together, clearing tokens.txt
#   * backs up every file it replaces and writes a rollback-compatible manifest BEFORE
#     mutating the card
#   * leaves GDB, HTC and every other sysmodule untouched
#   * default is a dry run; -Apply writes

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$SdRoot,
    [Parameter(Mandatory = $true)][string]$ExpectedVolumeSerial,
    [Parameter(Mandatory = $true)][string]$ExpectedCandidateSha256,
    # Pass the known stock image hash, or the literal ABSENT if no image is installed.
    [Parameter(Mandatory = $true)][string]$ExpectedCurrentSha256,
    [string]$Candidate = '',
    [switch]$RotateToken,
    [switch]$Apply
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repo = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if (-not $Candidate) {
    $Candidate = Join-Path $repo 'out\hil\build\candB\sys-autopilot.nsp'
}
if (-not (Test-Path -LiteralPath $Candidate)) { throw "candidate not found: $Candidate" }

$relExefs = 'atmosphere\contents\4200000000004150\exefs.nsp'
$relFlag = 'atmosphere\contents\4200000000004150\flags\boot2.flag'
$relSettings = 'atmosphere\config\system_settings.ini'
$relConfig = 'config\sys-autopilot\config.ini'
$relTokens = 'config\sys-autopilot\tokens.txt'
$emptySha = 'E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855'
$baselineSettings = 'DC87C2CC521AEB2E03A54A1C918FC589F1BCA5C6C7AD50A9D51E1B9448ADEB0D'

function Get-IniValue {
    param([string]$Text, [string]$Section, [string]$Key)
    $inSection = $false
    foreach ($line in ($Text -split "`r?`n")) {
        $t = $line.Trim()
        if ($t -match '^\[(.+)\]$') { $inSection = ($Matches[1].Trim() -eq $Section); continue }
        if ($inSection -and $t -match ('^{0}\s*=\s*(.*)$' -f [regex]::Escape($Key))) {
            return $Matches[1].Trim()
        }
    }
    return ''
}

if (-not $SdRoot.EndsWith('\')) { $SdRoot += '\' }
if (-not (Test-Path -LiteralPath $SdRoot)) { throw "SD root not found: $SdRoot" }
$vol = Get-CimInstance Win32_LogicalDisk -Filter "DeviceID='$($SdRoot.TrimEnd('\'))'"
if (-not $vol) { throw "no volume at $SdRoot" }
if ($vol.VolumeSerialNumber -ne $ExpectedVolumeSerial) {
    throw "volume serial mismatch: expected $ExpectedVolumeSerial, found $($vol.VolumeSerialNumber)"
}
foreach ($marker in @('atmosphere\package3', 'HATS_VERSION.txt', 'bootloader\hekate_ipl.ini', 'switch')) {
    if (-not (Test-Path -LiteralPath (Join-Path $SdRoot $marker))) { throw "SD marker missing: $marker" }
}

# --- candidate identity -------------------------------------------------------
$candidateHash = (Get-FileHash -LiteralPath $Candidate -Algorithm SHA256).Hash
if ($candidateHash -ne $ExpectedCandidateSha256.ToUpper()) {
    throw "candidate hash mismatch: $candidateHash != $($ExpectedCandidateSha256.ToUpper())"
}

# --- current image identity ---------------------------------------------------
$exefsPath = Join-Path $SdRoot $relExefs
$previousHash = if (Test-Path -LiteralPath $exefsPath) { (Get-FileHash -LiteralPath $exefsPath -Algorithm SHA256).Hash } else { $null }
if ($previousHash) {
    if ($ExpectedCurrentSha256 -eq 'ABSENT') { throw 'an image is installed but ABSENT was expected' }
    if ($previousHash -ne $ExpectedCurrentSha256.ToUpper()) {
        throw "current exefs hash mismatch: $previousHash != $($ExpectedCurrentSha256.ToUpper())"
    }
} else {
    if ($ExpectedCurrentSha256 -ne 'ABSENT') { throw 'no image installed but a concrete hash was expected' }
}

# --- B00 baseline and disabled optional services ------------------------------
$settingsPath = Join-Path $SdRoot $relSettings
if ((Get-FileHash -LiteralPath $settingsPath -Algorithm SHA256).Hash -ne $baselineSettings) {
    throw 'system_settings.ini is not the B00 baseline; resolve that first.'
}
if (Select-String -LiteralPath $settingsPath -Quiet -Pattern '^enable_standalone_gdbstub\s*=\s*u8!0x1') {
    throw 'GDB stub is enabled. B01 must keep it disabled.'
}
if (Select-String -LiteralPath $settingsPath -Quiet -Pattern '^enable_htc\s*=\s*u8!0x1') {
    throw 'HTC is enabled. B01 must keep it disabled.'
}
if (Test-Path -LiteralPath (Join-Path $SdRoot 'atmosphere\contents\00FF0000A53BB665')) {
    throw 'SysDVR sysmodule present; B01 must not boot alongside it.'
}

# --- authentication must exist in [server] ------------------------------------
$cfgPath = Join-Path $SdRoot $relConfig
if (-not (Test-Path -LiteralPath $cfgPath)) {
    throw "sys-autopilot config.ini missing ($cfgPath). Auto-start would be unauthenticated."
}
$cfgText = [System.IO.File]::ReadAllText($cfgPath)
$cfgToken = Get-IniValue $cfgText 'server' 'token'
$cfgUser = Get-IniValue $cfgText 'server' 'username'
$cfgPass = Get-IniValue $cfgText 'server' 'password'
$hasToken = ($cfgToken -match '^[0-9a-fA-F]{32,}$')
$hasBasic = ($cfgUser -ne '') -and ($cfgPass -ne '')
if (-not ($hasToken -or $hasBasic)) {
    throw 'sys-autopilot [server] has no usable credentials; refusing to enable auto-start.'
}
if ($Apply -and -not $RotateToken) {
    throw 'Refusing to enable auto-start with the install-era token. Re-run with -RotateToken.'
}

# --- current flag -------------------------------------------------------------
$flagPath = Join-Path $SdRoot $relFlag
$flagExisted = Test-Path -LiteralPath $flagPath
$oldFlagHash = if ($flagExisted) { (Get-FileHash -LiteralPath $flagPath -Algorithm SHA256).Hash } else { $null }
$flagNeedsWrite = (-not $flagExisted) -or ($oldFlagHash -ne $emptySha)

$imageChanged = ($previousHash -ne $candidateHash)
if (-not $imageChanged -and -not $flagNeedsWrite -and -not $RotateToken) {
    Write-Host 'B01 image and auto-start are already in place; nothing to do.'
    exit 0
}

$ts = Get-Date -Format 'yyyyMMdd-HHmmss'
$backupDir = Join-Path $repo "out\hil\sd-backups\$ts-b01"
$manifestDir = Join-Path $repo 'out\hil\manifests'

$manifest = [ordered]@{
    schemaVersion   = 1
    change          = 'B01 lightweight sys-autopilot'
    generatedUtc    = (Get-Date).ToUniversalTime().ToString('o')
    sdRoot          = $SdRoot
    volumeSerial    = $vol.VolumeSerialNumber
    backupDir       = $backupDir
    candidate       = $Candidate
    candidateSha256 = $candidateHash
    previousExefsSha256 = $previousHash
    gdbDisabled     = $true
    htcDisabled     = $true
    sysdvr          = 'verified absent'
    tokenRotated    = [bool]$RotateToken
    files           = @()
}

function Add-FileRecord {
    param($Relative, $Action, $OldHash, $NewHash, $Backup, $Purpose)
    $manifest.files += [ordered]@{
        relativeSdPath = $Relative
        action         = $Action
        oldSha256      = $OldHash
        newSha256      = $NewHash
        backupPath     = $Backup
        purpose        = $Purpose
    }
}

if ($imageChanged) {
    Add-FileRecord $relExefs $(if ($previousHash) { 'modified' } else { 'added' }) $previousHash $candidateHash (Join-Path $backupDir $relExefs) 'B01 resource-reduced sys-autopilot'
}
if ($flagNeedsWrite) {
    if ($flagExisted) {
        Add-FileRecord $relFlag 'modified' $oldFlagHash $emptySha (Join-Path $backupDir $relFlag) 'enable sys-autopilot auto-start'
    } else {
        Add-FileRecord $relFlag 'added' $null $emptySha $null 'enable sys-autopilot auto-start'
    }
}
if ($RotateToken) {
    Add-FileRecord $relConfig 'modified' (Get-FileHash -LiteralPath $cfgPath -Algorithm SHA256).Hash 'pending' (Join-Path $backupDir $relConfig) 'rotate bearer token'
}

Write-Host "mode: $(if ($Apply) { 'APPLY' } else { 'DRY RUN (pass -Apply)' })"
Write-Host "volume: $($vol.DeviceID) $($vol.FileSystem) serial=$($vol.VolumeSerialNumber)"
Write-Host "candidate: $candidateHash"
Write-Host "current exefs: $(if ($previousHash) { $previousHash } else { '<absent>' })"
Write-Host "image change: $imageChanged ; flag change: $flagNeedsWrite ; token rotation: $([bool]$RotateToken)"

if (-not $Apply) {
    Write-Host 'planned changes:'
    foreach ($f in $manifest.files) { Write-Host ("  {0,-9} {1}" -f $f.action, $f.relativeSdPath) }
    Write-Host 'dry run complete: no changes written'
    exit 0
}

# --- apply --------------------------------------------------------------------
New-Item -ItemType Directory -Force -Path $backupDir, $manifestDir | Out-Null

function Backup-File {
    param([string]$SourcePath, [string]$Relative, [string]$ExpectedHash)
    $dst = Join-Path $backupDir $Relative
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $dst) | Out-Null
    Copy-Item -LiteralPath $SourcePath -Destination $dst -Force
    if ((Get-FileHash -LiteralPath $dst -Algorithm SHA256).Hash -ne $ExpectedHash) { throw "backup verification failed: $Relative" }
    return $dst
}

if ($imageChanged -and $previousHash) { $null = Backup-File $exefsPath $relExefs $previousHash }
if ($flagExisted -and $flagNeedsWrite) { $null = Backup-File $flagPath $relFlag $oldFlagHash }
if ($RotateToken) { $null = Backup-File $cfgPath $relConfig (Get-FileHash -LiteralPath $cfgPath -Algorithm SHA256).Hash }

# New token, generated before the manifest is finalised so its hash can be recorded.
$newToken = $null
if ($RotateToken) {
    $bytes = New-Object byte[] 32
    $rng = [System.Security.Cryptography.RandomNumberGenerator]::Create()
    $rng.GetBytes($bytes); $rng.Dispose()
    $newToken = ($bytes | ForEach-Object { $_.ToString('x2') }) -join ''
    if ($newToken.Length -ne 64) { throw 'token generation failed' }
    $rx = [regex]::new('(?m)^[ \t]*token[ \t]*=[ \t]*.*$')
    $newCfgText = $rx.Replace($cfgText, "token = $newToken", 1)
    if (-not $rx.IsMatch($newCfgText) -or (($newCfgText -split "`n" | Where-Object { $_ -match '^[ \t]*token[ \t]*=' }).Count -ne 1)) {
        throw 'token rewrite assertion failed'
    }
    $newCfgHash = ([System.BitConverter]::ToString(
        [System.Security.Cryptography.SHA256]::Create().ComputeHash([System.Text.Encoding]::UTF8.GetBytes($newCfgText))
    ) -replace '-', '')
} else {
    $newCfgHash = $null
}
if ($RotateToken) {
    $manifest.files = @($manifest.files | ForEach-Object { if ($_.relativeSdPath -eq $relConfig) { $_.newSha256 = $newCfgHash }; $_ })
}

$manifest.files = @($manifest.files)
$manifestPath = Join-Path $manifestDir "$ts-b01-install.json"
[System.IO.File]::WriteAllText($manifestPath, ($manifest | ConvertTo-Json -Depth 6), [System.Text.UTF8Encoding]::new($false))

$hostTokenPath = Join-Path $env:LOCALAPPDATA 'sssvnx-hil\sys-autopilot.token'
$oldHostToken = if (Test-Path -LiteralPath $hostTokenPath) { (Get-Content -LiteralPath $hostTokenPath -Raw).Trim() } else { '' }
$tokensBackup = $null

try {
    if ($RotateToken) {
        [System.IO.File]::WriteAllBytes($cfgPath, [System.Text.Encoding]::UTF8.GetBytes($newCfgText))
        Set-Content -LiteralPath $hostTokenPath -Value $newToken -NoNewline -Encoding ascii
        $cardTok = (Select-String -LiteralPath $cfgPath -Pattern '^token = ([0-9a-f]{64})$').Matches[0].Groups[1].Value
        $hostTok = (Get-Content -LiteralPath $hostTokenPath -Raw).Trim()
        if ($cardTok -ne $hostTok) { throw 'token rotation mismatch between card and host' }
        if (Test-Path -LiteralPath (Join-Path $SdRoot $relTokens)) {
            $tokensBackup = Join-Path $backupDir $relTokens
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $tokensBackup) | Out-Null
            Copy-Item -LiteralPath (Join-Path $SdRoot $relTokens) -Destination $tokensBackup -Force
            Remove-Item -LiteralPath (Join-Path $SdRoot $relTokens) -Force
        }
    }
    if ($imageChanged) {
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $exefsPath) | Out-Null
        Copy-Item -LiteralPath $Candidate -Destination $exefsPath -Force
        if ((Get-FileHash -LiteralPath $exefsPath -Algorithm SHA256).Hash -ne $candidateHash) { throw 'deployed exefs hash mismatch' }
    }
    if ($flagNeedsWrite) {
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $flagPath) | Out-Null
        [System.IO.File]::WriteAllBytes($flagPath, [byte[]]@())
        if ((Get-FileHash -LiteralPath $flagPath -Algorithm SHA256).Hash -ne $emptySha) { throw 'boot2 flag creation failed' }
    }
} catch {
    try {
        if ($RotateToken) {
            if (Test-Path -LiteralPath (Join-Path $backupDir $relConfig)) { Copy-Item -LiteralPath (Join-Path $backupDir $relConfig) -Destination $cfgPath -Force }
            if ($oldHostToken) { Set-Content -LiteralPath $hostTokenPath -Value $oldHostToken -NoNewline -Encoding ascii }
            if ($tokensBackup -and (Test-Path -LiteralPath $tokensBackup)) { Copy-Item -LiteralPath $tokensBackup -Destination (Join-Path $SdRoot $relTokens) -Force }
        }
        if ($imageChanged) {
            if ($previousHash) { Copy-Item -LiteralPath (Join-Path $backupDir $relExefs) -Destination $exefsPath -Force }
            else { Remove-Item -LiteralPath $exefsPath -Force -ErrorAction SilentlyContinue }
        }
        if ($flagNeedsWrite -and -not $flagExisted) { Remove-Item -LiteralPath $flagPath -Force -ErrorAction SilentlyContinue }
    } catch { }
    throw
}

Write-Host "installed; manifest: $manifestPath"
Write-Host "undo: tools\hil\Rollback-SwitchSd.ps1 -Manifest '$manifestPath' -SdRoot '$SdRoot' -Apply"

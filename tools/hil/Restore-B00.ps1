# Restore sys-autopilot auto-start after the B00 boot-incident baseline.
#
# B00 removed the sysmodule's boot2 flag and restored system_settings.ini to its
# pre-install state. This script performs the exact inverse: it puts the
# quarantined flag back and verifies that the settings file is still the
# pre-install baseline (GDB stays disabled unless someone deliberately changes it).
#
# This re-enables auto-start only. It does not enable the GDB stub, SysDVR, or
# anything else that was disabled.

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$SdRoot,
    [Parameter(Mandatory = $true)][string]$ExpectedVolumeSerial,
    [string]$QuarantineRoot = '',
    [switch]$Apply
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repo = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
if (-not $QuarantineRoot) {
    $QuarantineRoot = Join-Path $repo 'out\hil\incidents\boot-2001-0132\quarantine'
}

$relFlag = 'atmosphere\contents\4200000000004150\flags\boot2.flag'
$relSettings = 'atmosphere\config\system_settings.ini'
$expectedBaselineSettings = 'DC87C2CC521AEB2E03A54A1C918FC589F1BCA5C6C7AD50A9D51E1B9448ADEB0D'

if (-not (Test-Path -LiteralPath $SdRoot)) { throw "SD root not found: $SdRoot" }
$vol = Get-CimInstance Win32_LogicalDisk -Filter "DeviceID='$($SdRoot.TrimEnd('\'))'"
if (-not $vol) { throw "no volume at $SdRoot" }
if ($vol.VolumeSerialNumber -ne $ExpectedVolumeSerial) {
    throw "volume serial mismatch: expected $ExpectedVolumeSerial, found $($vol.VolumeSerialNumber)"
}
foreach ($marker in @('atmosphere\package3', 'HATS_VERSION.txt', 'bootloader\hekate_ipl.ini')) {
    if (-not (Test-Path -LiteralPath (Join-Path $SdRoot $marker))) { throw "SD marker missing: $marker" }
}

$settingsPath = Join-Path $SdRoot $relSettings
$settingsHash = (Get-FileHash -LiteralPath $settingsPath -Algorithm SHA256).Hash
if ($settingsHash -ne $expectedBaselineSettings) {
    throw "system_settings.ini is not the pre-install baseline ($settingsHash). Refusing to re-enable."
}
if ((Select-String -LiteralPath $settingsPath -Pattern '^enable_standalone_gdbstub').Count -gt 0) {
    throw 'enable_standalone_gdbstub is active. Refusing: this restore enables auto-start only.'
}

$src = Join-Path $QuarantineRoot ($relFlag -replace '\\', '\')
if (-not (Test-Path -LiteralPath $src)) { throw "quarantined flag not found: $src" }
$srcHash = (Get-FileHash -LiteralPath $src -Algorithm SHA256).Hash
if ($srcHash -ne 'E3B0C44298FC1C149AFBF4C8996FB92427AE41E4649B934CA495991B7852B855') {
    throw "quarantined flag is not the expected empty flag ($srcHash)"
}

$dst = Join-Path $SdRoot $relFlag
Write-Host "mode: $(if ($Apply) { 'APPLY' } else { 'DRY RUN (pass -Apply)' })"
Write-Host "volume: $($vol.DeviceID) $($vol.FileSystem) serial=$($vol.VolumeSerialNumber)"
Write-Host "settings baseline: OK ($settingsHash)"
Write-Host "copy: $src -> $dst"

if ($Apply) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $dst) | Out-Null
    Copy-Item -LiteralPath $src -Destination $dst -Force
    if (-not (Test-Path -LiteralPath $dst)) { throw 'flag copy failed' }
    if ((Get-FileHash -LiteralPath $dst -Algorithm SHA256).Hash -ne $srcHash) { throw 'flag hash mismatch after copy' }
    Write-Host 'restored: sys-autopilot auto-start re-enabled (GDB still disabled)'
} else {
    Write-Host 'dry run complete: no changes written'
}

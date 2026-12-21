<#
.SYNOPSIS
    Configure and build the SSSV native source route with the verified toolchain
    environment.

.DESCRIPTION
    The native route depends on separate tool families that the default
    Windows PATH does not compose correctly:

      * Git for Windows  - byte-preserving `git cat-file`, pin verification.
                           MUST come first: the MSYS2 git in
                           C:\devkitPro\msys2\usr\bin has no core.autocrlf setting
                           and reports every CRLF worktree file as modified.
      * CMake + Ninja    - installed under the Visual Studio BuildTools CMake
                           extensions; neither is on the default PATH.
      * Python 3         - used by game staging tools and by the SDK's
                           portable UAM symbol rename script.
      * devkitA64 tools  - cross compiler/binutils and NRO tools.

    The SDK owns its Switch build compatibility (no MSYS2 sh/awk/grep shell
    pipeline is used). This script composes the PATH for the configure and
    Ninja processes, records the resolved tools, and runs CMake. It does not
    install anything and does not modify any pinned checkout.

.EXAMPLE
    pwsh switch/native/tools/build_native.ps1 -Fresh -BuildDir out/native/build-n03
    pwsh switch/native/tools/build_native.ps1 -Fresh `
      -BuildDir out/native/release-0.1.0-preview.1 `
      -GameStageDir out/native/staged/release-0.1.0-preview.1 `
      -BuildId sssv-nx-0.1.0-preview.1 -ReleaseVersion 0.1.0-preview.1 `
      -LinkGame -Overlay2Linked -NativeAudio
#>
[CmdletBinding()]
param(
    [string]$BuildDir = 'out/native/build-n03',
    [switch]$Fresh,
    [switch]$NoConfigure,
    [switch]$NoBuild,
    [switch]$ProbeTools,
    [string]$Target = '',
    [switch]$LinkGame,
    [switch]$Overlay2Linked,
    [string]$Overlay2DataGroups = 'all',
    [string]$GameStageDir = '',
    [switch]$Diagnostic,
    [switch]$EarlyBootDiagnostic,
    [switch]$NativeAudio,
    [string]$BuildId = '',
    [string]$ReleaseVersion = '',
    [string]$RomPath = '',
    [string]$ImagePython = '',
    [int]$Jobs = 0
)

$ErrorActionPreference = 'Stop'

$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$vsCmake = 'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake'
$gitCmd = 'C:\Program Files\Git\cmd'
$dkpTools = 'C:\devkitPro\tools\bin'
$dkpBin = 'C:\devkitPro\devkitA64\bin'

foreach ($p in @($vsCmake, $gitCmd, $dkpTools, $dkpBin)) {
    if (-not (Test-Path $p)) { throw "required tool directory missing: $p" }
}

$env:DEVKITPRO = 'C:/devkitPro'
# Git for Windows first (autocrlf-aware), then CMake/Ninja, then devkitPro.
$env:PATH = @($gitCmd, (Join-Path $vsCmake 'CMake\bin'), (Join-Path $vsCmake 'Ninja'),
    $dkpTools, $dkpBin, $env:PATH) -join ';'

$cmake = Join-Path $vsCmake 'CMake\bin\cmake.exe'
$ninja = Join-Path $vsCmake 'Ninja\ninja.exe'

function Resolve-Tools {
    $rows = foreach ($n in 'git', 'cmake', 'ninja', 'python') {
        $c = Get-Command $n -ErrorAction SilentlyContinue
        [pscustomobject]@{ tool = $n; path = if ($c) { $c.Source } else { 'NOT FOUND' } }
    }
    return $rows
}

$tools = Resolve-Tools
Write-Host '--- resolved tools (configure/Ninja PATH) ---'
$tools | ForEach-Object { Write-Host ("{0,-6} {1}" -f $_.tool, $_.path) }
foreach ($row in $tools) {
    if ($row.path -eq 'NOT FOUND') { throw "$($row.tool) not found on configured PATH" }
}

if ($ProbeTools) {
    Write-Host '--- tool versions ---'
    & git --version
    & cmake --version | Select-Object -First 1
    & ninja --version
    & python --version
}

$buildPath = if ([System.IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $repo $BuildDir }
$buildPath = [System.IO.Path]::GetFullPath($buildPath)
$allowedRoot = [System.IO.Path]::GetFullPath((Join-Path $repo 'out'))
$allowedPrefix = $allowedRoot.TrimEnd('\', '/') + [System.IO.Path]::DirectorySeparatorChar
if (-not $buildPath.StartsWith($allowedPrefix, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "BuildDir must be inside $allowedRoot (got: $buildPath); refusing to create or delete outside the project out/ tree"
}
function Resolve-StageDir {
    param([string]$Value, [string]$Label)
    if (-not $Value) { return '' }
    $candidate = if ([System.IO.Path]::IsPathRooted($Value)) { $Value } else { Join-Path $repo $Value }
    $full = [System.IO.Path]::GetFullPath($candidate)
    if (-not $full.StartsWith($allowedPrefix, [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "$Label must be a child directory of $allowedRoot (got: $full); refusing destructive staging outside the project out/ tree"
    }
    return $full
}
$gameStagePath = Resolve-StageDir $GameStageDir '-GameStageDir'
if ($Fresh -and (Test-Path $buildPath)) {
    Write-Host "removing build directory $buildPath"
    Remove-Item -Recurse -Force $buildPath
}
New-Item -ItemType Directory -Force -Path $buildPath | Out-Null

New-Item -ItemType Directory -Force -Path (Join-Path $buildPath 'evidence') | Out-Null
$toolReport = Join-Path $buildPath 'evidence\tools.txt'
$lines = @(
    "date_utc=$([DateTime]::UtcNow.ToString('yyyy-MM-ddTHH:mm:ssZ'))",
    "DEVKITPRO=$env:DEVKITPRO",
    "PATH=$env:PATH"
) + ($tools | ForEach-Object { ("{0}={1}" -f $_.tool, $_.path) })
$lines | Set-Content -Encoding utf8 $toolReport

$configureArgs = @(
    '-S', (Join-Path $repo 'switch'),
    '-B', $buildPath,
    '-G', 'Ninja',
    "-DCMAKE_MAKE_PROGRAM=$ninja",
    "-DCMAKE_TOOLCHAIN_FILE=$(Join-Path $repo 'switch\toolchain-nintendo-switch.cmake')",
    '-DSSSVNX_BUILD_GAME=OFF',
    '-DSSSVNX_BUILD_NATIVE=ON',
    '-DSSSVNX_NATIVE_LUS=ON'
)
# Always state the mode: relying on a cached value makes the same command line
# mean different things in different build directories.
if ($EarlyBootDiagnostic -and -not $Diagnostic) {
    throw "EarlyBootDiagnostic requires Diagnostic (SSSVNX_NATIVE_DIAGNOSTIC=ON)"
}
$configureArgs += "-DSSSVNX_NATIVE_LINK_GAME=$($(if ($LinkGame) { 'ON' } else { 'OFF' }))"
$configureArgs += "-DSSSVNX_NATIVE_OVERLAY2_LINKED=$($(if ($Overlay2Linked) { 'ON' } else { 'OFF' }))"
if ([string]::IsNullOrWhiteSpace($Overlay2DataGroups)) {
    $Overlay2DataGroups = 'all'
}
$Overlay2DataGroups = $Overlay2DataGroups.Trim()
$configureArgs += "-DSSSVNX_OVERLAY2_DATA_GROUPS=$Overlay2DataGroups"
if ($Overlay2Linked -and -not $LinkGame) {
    throw "Overlay2Linked requires LinkGame (SSSVNX_NATIVE_OVERLAY2_LINKED needs the game archive)"
}
if ($NativeAudio -and -not $LinkGame) {
    throw "NativeAudio requires LinkGame (native game audio needs the staged game archive)"
}
# Narrow release identity option: selects the NACP display version and the
# About-screen version without touching BuildId or the diagnostic identities.
# Empty keeps the existing diagnostic-aware 0.1.0-m04a* NACP behavior.
if ($ReleaseVersion -and $ReleaseVersion -notmatch '\A[A-Za-z0-9._-]{1,15}\z') {
    throw "ReleaseVersion must match [A-Za-z0-9._-]{1,15} (got '$ReleaseVersion')"
}
if ($ReleaseVersion -and ($Diagnostic -or $EarlyBootDiagnostic)) {
    throw "ReleaseVersion cannot be combined with Diagnostic or EarlyBootDiagnostic (diagnostic NACP identities are preserved)"
}
if ($ReleaseVersion -and -not $LinkGame) {
    throw "ReleaseVersion requires LinkGame (release identity is for the linked game NRO)"
}
# Cross-builds must isolate the game staging tree before the first configure:
# stage_game_sources.py removes/recreates its stage, so a fresh build directory
# alone is not isolation. The SDK is consumed directly from its pinned clean
# checkout and is never staged/modified by the consumer.
if ($gameStagePath) { $configureArgs += "-DSSSVNX_GAME_STAGE_DIR=$($gameStagePath.Replace('\', '/'))" }
$configureArgs += "-DSSSVNX_NATIVE_DIAGNOSTIC=$($(if ($Diagnostic) { 'ON' } else { 'OFF' }))"
$configureArgs += "-DSSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC=$($(if ($EarlyBootDiagnostic) { 'ON' } else { 'OFF' }))"
$configureArgs += "-DSSSVNX_NATIVE_AUDIO=$($(if ($NativeAudio) { 'ON' } else { 'OFF' }))"
$configureArgs += "-DSSSVNX_NATIVE_RELEASE_VERSION=$ReleaseVersion"
# Always pass the current pins.cmake values so a stale CMake cache entry from
# an older build directory cannot override an updated pin default.
$pinsText = Get-Content -Raw -Encoding utf8 (Join-Path $repo 'switch\native\pins.cmake')
foreach ($pinVar in @('SSSVNX_SSSV_PIN', 'SSSVNX_LUS_PIN', 'SSSVNX_LUS_UPSTREAM_BASE')) {
    if ($pinsText -match ('set\(' + $pinVar + ' "([0-9a-fA-F]{40})"')) {
        $configureArgs += "-D$pinVar=$($Matches[1])"
    } else {
        throw "pin $pinVar missing from switch/native/pins.cmake"
    }
}
if ($BuildId -and $BuildId -notmatch '\A[A-Za-z0-9._-]{1,64}\z') {
    throw "BuildId must match [A-Za-z0-9._-]{1,64} (got '$BuildId')"
}
# Always pass the effective ID so a cached custom/diagnostic ID can never leak
# into a later normal configure of the same build directory.
$effectiveBuildId = if ($BuildId) {
    $BuildId
} elseif ($EarlyBootDiagnostic) {
    'm04a-bootdiag-20261214'
} elseif ($Diagnostic) {
    'm04a-diag-20261214'
} else {
    'm04a-native-bringup'
}
$configureArgs += "-DSSSVNX_NATIVE_BUILD_ID=$effectiveBuildId"
if ($RomPath) { $configureArgs += "-DSSSVNX_ROM_PATH=$RomPath" }
if ($ImagePython) { $configureArgs += "-DSSSVNX_IMAGE_PYTHON=$ImagePython" }

if (-not $NoConfigure) {
    Write-Host "--- configure ---"
    Write-Host ("$cmake " + ($configureArgs -join ' '))
    & $cmake @configureArgs
    if ($LASTEXITCODE -ne 0) { throw "configure failed ($LASTEXITCODE)" }
}

if (-not $NoBuild) {
    $buildArgs = @('--build', $buildPath)
    if ($Jobs -gt 0) { $buildArgs += @('--parallel', $Jobs) }
    if ($Target) { $buildArgs += @('--target', $Target) }
    Write-Host "--- build ---"
    Write-Host ("$cmake " + ($buildArgs -join ' '))
    & $cmake @buildArgs
    if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
}

Write-Host "OK: $buildPath"

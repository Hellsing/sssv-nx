<#
.SYNOPSIS
    Configure and build the SSSV native source route with the verified toolchain
    environment.

.DESCRIPTION
    The native route depends on three separate tool families that the default
    Windows PATH does not compose correctly:

      * Git for Windows  - byte-preserving `git cat-file`, pin verification.
                           MUST come first: the MSYS2 git in
                           C:\devkitPro\msys2\usr\bin has no core.autocrlf setting
                           and reports every CRLF worktree file as modified.
      * CMake + Ninja    - installed under the Visual Studio BuildTools CMake
                           extensions; neither is on the default PATH.
      * devkitPro MSYS2  - GNU sh/awk/grep used by libultraship's uam symbol
                           rename step. The default PATH has no sh/awk at all and
                           a non-GNU Embarcadero grep, which silently produces an
                           empty rename file.

    This script composes that PATH for the configure and Ninja processes,
    records the resolved tools, and runs CMake. It does not install anything
    and does not modify any pinned checkout.

.EXAMPLE
    pwsh switch/native/tools/build_native.ps1 -Fresh -BuildDir out/native/build-n03
#>
[CmdletBinding()]
param(
    [string]$BuildDir = 'out/native/build-n03',
    [switch]$Fresh,
    [switch]$NoConfigure,
    [switch]$NoBuild,
    [switch]$ProbeTools,
    [string]$Seed = '',
    [string]$Target = '',
    [switch]$LinkGame,
    [switch]$Overlay2Linked,
    [string]$Overlay2DataGroups = 'all',
    [string]$GameStageDir = '',
    [string]$LusStageDir = '',
    [string]$ImGuiStageDir = '',
    [switch]$Diagnostic,
    [switch]$EarlyBootDiagnostic,
    [string]$BuildId = '',
    [string]$RomPath = '',
    [string]$ImagePython = '',
    [int]$Jobs = 0
)

$ErrorActionPreference = 'Stop'

$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$vsCmake = 'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake'
$gitCmd = 'C:\Program Files\Git\cmd'
$msys2Bin = 'C:\devkitPro\msys2\usr\bin'
$dkpTools = 'C:\devkitPro\tools\bin'
$dkpBin = 'C:\devkitPro\devkitA64\bin'

foreach ($p in @($vsCmake, $gitCmd, $msys2Bin, $dkpTools, $dkpBin)) {
    if (-not (Test-Path $p)) { throw "required tool directory missing: $p" }
}

$env:DEVKITPRO = 'C:/devkitPro'
# Git for Windows first (autocrlf-aware), then CMake/Ninja, then the GNU shell
# tools, then the devkitPro host tools and cross binutils.
$env:PATH = @($gitCmd, (Join-Path $vsCmake 'CMake\bin'), (Join-Path $vsCmake 'Ninja'),
    $msys2Bin, $dkpTools, $dkpBin, $env:PATH) -join ';'

$cmake = Join-Path $vsCmake 'CMake\bin\cmake.exe'
$ninja = Join-Path $vsCmake 'Ninja\ninja.exe'

function Resolve-Tools {
    $rows = foreach ($n in 'git', 'cmake', 'ninja', 'sh', 'awk', 'grep') {
        $c = Get-Command $n -ErrorAction SilentlyContinue
        [pscustomobject]@{ tool = $n; path = if ($c) { $c.Source } else { 'NOT FOUND' } }
    }
    return $rows
}

$tools = Resolve-Tools
Write-Host '--- resolved tools (configure/Ninja PATH) ---'
$tools | ForEach-Object { Write-Host ("{0,-6} {1}" -f $_.tool, $_.path) }
foreach ($n in 'sh', 'awk', 'grep') {
    $row = $tools | Where-Object { $_.tool -eq $n }
    if ($row.path -eq 'NOT FOUND' -or $row.path -notlike "$msys2Bin*") {
        throw "$n does not resolve to $msys2Bin (got: $($row.path))"
    }
}

if ($ProbeTools) {
    Write-Host '--- sh -c resolution (the shape libultraship uses for uam) ---'
    & sh -c 'command -v sh; command -v awk; command -v grep; sh --version 2>/dev/null | head -1; awk --version | head -1; grep --version | head -1'
    if ($LASTEXITCODE -ne 0) { throw "sh probe failed ($LASTEXITCODE)" }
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
$lusStagePath = Resolve-StageDir $LusStageDir '-LusStageDir'
$imguiStagePath = Resolve-StageDir $ImGuiStageDir '-ImGuiStageDir'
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
if ($Seed) { $configureArgs += "-DSSSVNX_IMGUI_SEED=$Seed" }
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
# Cross-builds must isolate all three staging trees before the first configure:
# stage_game_sources.py removes/recreates its stage and the other stagers are
# shared by default, so a fresh build directory alone is not isolation.
if ($gameStagePath) { $configureArgs += "-DSSSVNX_GAME_STAGE_DIR=$($gameStagePath.Replace('\', '/'))" }
if ($lusStagePath) { $configureArgs += "-DSSSVNX_LUS_STAGE_DIR=$($lusStagePath.Replace('\', '/'))" }
if ($imguiStagePath) { $configureArgs += "-DSSSVNX_IMGUI_STAGE_DIR=$($imguiStagePath.Replace('\', '/'))" }
$configureArgs += "-DSSSVNX_NATIVE_DIAGNOSTIC=$($(if ($Diagnostic) { 'ON' } else { 'OFF' }))"
$configureArgs += "-DSSSVNX_NATIVE_EARLY_BOOT_DIAGNOSTIC=$($(if ($EarlyBootDiagnostic) { 'ON' } else { 'OFF' }))"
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

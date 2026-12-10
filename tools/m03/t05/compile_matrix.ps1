<#
    M03-T05: full RT64 translation-unit compile matrix.

    Measures every translation unit of the pinned RT64 renderer that the Switch
    target can plausibly need, with the real devkitA64 cross compiler and RT64's
    own compile definitions. Read-only with respect to both source trees.

    Design notes
    ------------
    * The inventory is parsed from RT64's CMakeLists.txt `SOURCES` list, because
      that list -- not a directory glob -- is what the shipped target compiles.
      A glob is also emitted so the delta is visible.
    * `contrib/` and `gui/` are excluded per the accepted T05 scope. `src/apple/`
      and `src/imgui/` are excluded as verified platform/frontend conditions and
      are still counted, so no unit is silently dropped.
    * `-DHLSL_CPU -DFFX_GCC -DIMGUI_IMPL_VULKAN_NO_PROTOTYPES` are RT64's real
      directory-wide definitions (CMakeLists.txt:295-299). Omitting HLSL_CPU
      measures a configuration that never ships.
    * `-DRT_ENABLED=0` is passed for parity with the T04 probe but is a no-op in
      this pin: `RT_ENABLED` is never defined anywhere in the tree, so every
      `#if RT_ENABLED` block already evaluates to 0.
    * Generated shader blob headers are supplied as clearly-labelled empty
      placeholders so a unit is measured past its `#include`. Placeholders are
      compile scaffolding only; they are not shaders and prove nothing about
      shader correctness. Without them a unit that includes a blob header stops
      before any real source is seen.
    * Diagnostics are deduplicated on (severity, normalized message) so a
      cascading template or header error counts once.

    Usage:
      pwsh -File tools/m03/t05/compile_matrix.ps1 -Standard cxx17 -Pass baseline
      pwsh -File tools/m03/t05/compile_matrix.ps1 -Standard cxx20 -Pass baseline
      pwsh -File tools/m03/t05/compile_matrix.ps1 -Standard cxx17 -Pass rt64iface
#>
[CmdletBinding()]
param(
    [ValidateSet('cxx17', 'cxx20', 'cxx23')][string]$Standard = 'cxx17',
    [ValidateSet('baseline', 'rt64iface')][string]$Pass = 'baseline',
    [string]$Rt64Root = 'C:\Users\laris\OneDrive\Dokumente\SSSV-upstream\lib\rt64',
    [string]$PlumeDir = '',
    [string]$DevkitPro = 'C:\devkitPro',
    [string]$OutDir = 'C:\tools\sssv-m03\logs\t05',
    [switch]$NoZstd,
    [switch]$KeepPlaceholders
)

$ErrorActionPreference = 'Stop'

# ---------------------------------------------------------------------------
# Toolchain. Absolute paths only: the global PATH must not be relied on.
# ---------------------------------------------------------------------------
$gpp = Join-Path $DevkitPro 'devkitA64\bin\aarch64-none-elf-g++.exe'
if (-not (Test-Path $gpp)) { throw "devkitA64 g++ not found: $gpp" }
$gcc = Join-Path $DevkitPro 'devkitA64\bin\aarch64-none-elf-gcc.exe'

$srcRoot = Join-Path $Rt64Root 'src'
if (-not (Test-Path $srcRoot)) { throw "RT64 source root not found: $srcRoot" }

$sa2Plume = Join-Path $env:TEMP 'sssv-research\sa2-nx\app\thirdparty\plume'
if ([string]::IsNullOrWhiteSpace($PlumeDir)) {
    $PlumeDir = if ($Pass -eq 'rt64iface') {
        Join-Path $srcRoot 'contrib\plume'
    } else {
        $sa2Plume
    }
}
if (-not (Test-Path (Join-Path $PlumeDir 'plume_render_interface.h'))) {
    throw "plume interface not found under: $PlumeDir"
}

$stdFlag = switch ($Standard) { 'cxx17' { '-std=gnu++17' } 'cxx20' { '-std=gnu++20' } 'cxx23' { '-std=gnu++23' } }

$runId = "t05-$Pass-$Standard$(if ($NoZstd) { '-nozstd' })"
$runDir = Join-Path $OutDir $runId
$logDir = Join-Path $runDir 'logs'
$genDir = Join-Path $runDir 'generated'
New-Item -ItemType Directory -Force -Path $runDir, $logDir, $genDir | Out-Null

# ---------------------------------------------------------------------------
# Shader blob placeholders.
# Symbols match src/tools/file_to_c/file_to_c.cpp:59-81 exactly:
#   extern "C" { extern const char <Name>[N]; extern const size_t <Name>_size; }
# ---------------------------------------------------------------------------
$blobHeaders = Get-ChildItem $srcRoot -Recurse -File -Include *.cpp, *.h |
    Where-Object { $_.FullName -notmatch '\\contrib\\' } |
    Select-String -Pattern '#\s*include\s+"(shaders/[^"]+\.spirv\.h)"' |
    ForEach-Object { $_.Matches[0].Groups[1].Value } | Sort-Object -Unique
$rwHeaders = Get-ChildItem $srcRoot -Recurse -File -Include *.cpp, *.h |
    Where-Object { $_.FullName -notmatch '\\contrib\\' } |
    Select-String -Pattern '#\s*include\s+"(shaders/[^"]+\.rw\.h)"' |
    ForEach-Object { $_.Matches[0].Groups[1].Value } | Sort-Object -Unique

foreach ($rel in @($blobHeaders) + @($rwHeaders)) {
    $target = Join-Path $genDir ($rel -replace '/', '\')
    New-Item -ItemType Directory -Force -Path (Split-Path $target) | Out-Null
    # Symbol name follows the CMake build_* helper, not the include filename:
    #   cmake_path(GET OUTNAME STEM)  ->  e.g. .../RasterVSSpecConstant.hlsl -> RasterVSSpecConstant
    #   file_to_c <spv> <TARGET_NAME>BlobSPIRV ...   (CMakeLists.txt:117-121)
    #   preprocess_shader -> file_to_c ... <TARGET_NAME>Text ...  (CMakeLists.txt:242-244)
    $leaf = Split-Path $rel -Leaf
    if ($leaf -like '*.spirv.h') {
        $stem = $leaf -replace '\.spirv\.h$', ''
        if ($stem -like '*.hlsl') { $stem = $stem -replace '\.hlsl$', '' }
        $symbol = "${stem}BlobSPIRV"
    } else {
        $stem = $leaf -replace '\.rw\.h$', ''
        if ($stem -like '*.hlsli') { $stem = $stem -replace '\.hlsli$', '' }
        $symbol = "${stem}Text"
    }
    @(
        '// M03-T05 compile-matrix placeholder. NOT a shader.',
        '// Generated to let a translation unit be measured past its #include;',
        '// it carries no shader bytes and proves nothing about shader correctness.',
        '#ifdef __cplusplus',
        'extern "C" {',
        '#endif',
        '#include <stddef.h>',
        "extern const char ${symbol}[16];",
        "extern const size_t ${symbol}_size;",
        '#ifdef __cplusplus',
        '}',
        '#endif'
    ) | Set-Content -Path $target -Encoding ASCII
}

# ---------------------------------------------------------------------------
# Include path, in precedence order.
#   Serial 1: the plume interface under test. For `baseline` this is the
#             vendored sa2-nx superset; RT64's own copy is then still on the
#             path in its real position, so the substitution is by precedence
#             and not by omission.
# ---------------------------------------------------------------------------
$incOrdered = @(
    $PlumeDir
    (Join-Path $genDir '')                      # generated shader blobs
    $srcRoot                                    # RT64's own include_directories, CMakeLists:417
    (Join-Path $srcRoot 'contrib')              # :418
    (Join-Path $srcRoot 'contrib\plume')        # :419 (real position of RT64's interface)
    (Join-Path $srcRoot 'contrib\imgui')        # :420
    (Join-Path $srcRoot 'contrib\hlslpp\include')   # :421
    (Join-Path $srcRoot 'contrib\mupen64plus-core\src\api') # :422
    (Join-Path $srcRoot 'contrib\nativefiledialog-extended\src\include') # :423
    (Join-Path $DevkitPro 'libnx\include')
    (Join-Path $DevkitPro 'portlibs\switch\include')
)
if (-not $NoZstd) {
    # RT64's Windows build adds `${zstd_SOURCE_DIR}/lib` (CMakeLists:474); the
    # zstd target exports the same directory as an interface include everywhere.
    $incOrdered += (Join-Path $srcRoot 'contrib\zstd\lib')
}
$incArgs = @()
foreach ($d in $incOrdered) { $incArgs += ('-I' + $d.TrimEnd('\')) }

# RT64's real definitions (CMakeLists.txt:295-299) plus the Switch target's own.
$defArgs = @(
    '-DHLSL_CPU'
    '-DFFX_GCC'
    '-DIMGUI_IMPL_VULKAN_NO_PROTOTYPES'
    '-D__SWITCH__'
    '-DRT_ENABLED=0'
    '-D_GNU_SOURCE'
)

$commonFlags = @(
    $stdFlag
    '-fsyntax-only'
    # RT64 sets no -fno-exceptions anywhere (CMakeLists.txt has no exception
    # flag). Disabling exceptions invents an incompatibility: the JSON error
    # path in rt64_user_configuration.cpp uses try/catch, so a -fno-exceptions
    # probe reports a failure that the real build never has.
    '-march=armv8-a+crc+crypto'
    '-mtune=cortex-a57'
    '-mtp=soft'
    # RT64 applies -Wall/-Wextra only when the compiler is Clang
    # (CMakeLists.txt:82-89). This profile applies them anyway so the warning
    # count measures code health rather than upstream's GCC default; it can only
    # add warnings, never errors.
    '-Wall'
    '-Wextra'
    # RT64's own -Wno- list, minus the flags that only exist in Clang.
    '-Wno-unused-parameter'
    '-Wno-unused-variable'
    '-Wno-unused-function'
    '-Wno-unused-but-set-variable'
    '-Wno-missing-field-initializers'
    '-Wno-switch'
    '-Wno-tautological-undefined-compare'
    '-Wno-ignored-attributes'
)

function Get-Rel($p) { $p.Replace($Rt64Root, '').TrimStart('\').Replace('\', '/') }

# ---------------------------------------------------------------------------
# Inventory.
# ---------------------------------------------------------------------------
$cmakeText = Get-Content (Join-Path $Rt64Root 'CMakeLists.txt') -Raw
$sourcesBlock = [regex]::Match($cmakeText, 'set\s*\(SOURCES(.*?)\n\)', 'Singleline')
if (-not $sourcesBlock.Success) { throw 'could not parse the SOURCES list from RT64 CMakeLists.txt' }
$listed = [regex]::Matches($sourcesBlock.Groups[1].Value, '\$\{PROJECT_SOURCE_DIR\}/(src/[^"]+\.(?:cpp|c|mm))') |
    ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique

$onDisk = Get-ChildItem $srcRoot -Recurse -File -Include *.cpp, *.c, *.mm |
    ForEach-Object { Get-Rel $_.FullName } | Sort-Object -Unique

# Every unit gets exactly one disposition. No unit disappears.
function Get-Disposition {
    param([string]$Rel)
    if ($Rel -match '/contrib/') { return @('EXCLUDED_SCOPE', 'contrib/ excluded by accepted T05 scope') }
    if ($Rel -match '^src/gui/') { return @('EXCLUDED_SCOPE', 'gui/ excluded by accepted T05 scope (desktop debugger frontend)') }
    if ($Rel -match '^src/apple/') { return @('EXCLUDED_PLATFORM', 'Apple-only source, added by CMakeLists:451-457 under if(APPLE)') }
    if ($Rel -match '^src/imgui/') { return @('EXCLUDED_PLATFORM', 'ImGui SDL2 platform backend; desktop frontend, needs SDL2 window') }
    if ($Rel -match '^src/tools/') { return @('EXCLUDED_TOOL', 'host-side desktop tool, never part of the renderer target') }
    if ($listed -contains $Rel) { return @('IN_SCOPE', 'listed in the rt64 target SOURCES and inside the accepted scope') }
    return @('UNLISTED', 'present on disk but not in the rt64 target (contrib sub-projects and examples)')
}

$inventory = foreach ($rel in $onDisk) {
    $d = Get-Disposition $rel
    [pscustomobject]@{
        Unit          = $rel
        Disposition   = $d[0]
        Reason        = $d[1]
        InCmakeSources = ($listed -contains $rel)
    }
}
$inventory | Export-Csv (Join-Path $runDir 'inventory.csv') -NoTypeInformation -Encoding UTF8

$scopeUnits = $inventory | Where-Object { $_.Disposition -eq 'IN_SCOPE' } | ForEach-Object { $_.Unit }

# ---------------------------------------------------------------------------
# Compile.
# ---------------------------------------------------------------------------
$records = @()
$i = 0
foreach ($rel in $scopeUnits) {
    $i++
    $path = Join-Path $Rt64Root ($rel -replace '/', '\')
    $leaf = [IO.Path]::GetFileNameWithoutExtension($path)
    $log = Join-Path $logDir ("{0}.log" -f ($rel -replace '[/\\]', '_'))

    $argv = @($commonFlags) + @($defArgs) + @($incArgs) + @($path)
    # Capture through System.Diagnostics directly. Windows PowerShell rewrites a
    # native command's stderr into ErrorRecord text, which corrupts the log and
    # truncates diagnostics at the first colon in a message.
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $gpp
    $psi.Arguments = (($argv | ForEach-Object { if ($_ -match '\s') { '"' + $_ + '"' } else { $_ } }) -join ' ')
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.StandardOutputEncoding = [Text.Encoding]::UTF8
    $psi.StandardErrorEncoding = [Text.Encoding]::UTF8

    $sw = [Diagnostics.Stopwatch]::StartNew()
    $proc = [System.Diagnostics.Process]::Start($psi)
    $outTask = $proc.StandardOutput.ReadToEndAsync()
    $errTask = $proc.StandardError.ReadToEndAsync()
    $proc.WaitForExit()
    $exit = $proc.ExitCode
    $sw.Stop()

    $lines = @()
    $so = $outTask.Result; $se = $errTask.Result
    if ($so) { $lines += @($so -split "`r?`n" | Where-Object { $_ -ne '' }) }
    if ($se) { $lines += @($se -split "`r?`n" | Where-Object { $_ -ne '' }) }
    $lines | Set-Content -Path $log -Encoding UTF8
    $proc.Dispose()

    $errLines = @($lines | Where-Object { $_ -match ':\s*(error|fatal error):' })
    $warnLines = @($lines | Where-Object { $_ -match ':\s*warning:' })

    # Deduplicate on (severity, message without location) so cascades count once.
    $distinct = @{}
    foreach ($l in $errLines) {
        $m = [regex]::Match($l, '^(.+?):(\d+):(?:(\d+):)?\s*(fatal error|error):\s*(.+)$')
        if ($m.Success) {
            $key = "$($m.Groups[4].Value)|$($m.Groups[5].Value.Trim())"
            if (-not $distinct.ContainsKey($key)) {
                $distinct[$key] = [pscustomobject]@{
                    File    = $m.Groups[1].Value
                    Line    = [int]$m.Groups[2].Value
                    Col     = if ($m.Groups[3].Value) { [int]$m.Groups[3].Value } else { 0 }
                    Kind    = $m.Groups[4].Value
                    Message = $m.Groups[5].Value.Trim()
                }
            }
        } elseif (-not $distinct.ContainsKey($l)) {
            $distinct[$l] = [pscustomobject]@{ File = ''; Line = 0; Col = 0; Kind = 'error'; Message = $l.Trim() }
        }
    }
    $distinctList = @($distinct.Values)
    $first = if ($distinctList.Count -gt 0) { $distinctList[0] } else { $null }

    # Root-cause classification, in priority order, from the observed diagnostics.
    $cat = 'PASS'
    if ($exit -ne 0) {
        $blob = ($errLines -join "`n")
        $allText = ($lines -join "`n")
        if ($allText -match 'internal compiler error') { $cat = 'TOOLCHAIN_ICE' }
        elseif ($first -and $first.Kind -eq 'fatal error' -and $first.Message -match "No such file or directory") {
            $missing = ([regex]::Match($first.Message, '([^\\/:]+\.(h|hpp)): No such file')).Groups[1].Value
            $cat = switch -Regex ($missing) {
                '^SDL' { 'MISSING_DEP_SDL' }
                '^zstd' { 'MISSING_DEP_ZSTD' }
                '^uam_api' { 'MISSING_DEP_UAM' }
                '^deko3d' { 'MISSING_DEP_DEKO3D' }
                '^switch\.h$' { 'MISSING_DEP_LIBNX' }
                default { 'MISSING_HEADER_OTHER' }
            }
            if ($cat -eq 'MISSING_HEADER_OTHER') { $cat = 'MISSING_HEADER_OTHER:' + $missing }
        }
        elseif ($blob -match 'static_assert failed: .?Unimplemented|static_assert\(false, "Unimplemented"\)') { $cat = 'PLATFORM_THREAD' }
        elseif ($blob -match 'char8_t') { $cat = 'LANG_CHAR8_T_CXX20' }
        elseif ($blob -match 'SDL_Event|SDL_Window|SDL_HINT|SDL_GetTicks|SDL_Init|SDL_') { $cat = 'PLATFORM_SDL_TYPES' }
        elseif ($blob -match 'Plume|plume_render_interface|plume::') { $cat = 'INTERFACE_PLUME' }
        elseif ($blob -match 'was not defined for this platform') { $cat = 'PLATFORM_RENDERWINDOW' }
        elseif ($blob -match 'RenderWindow') { $cat = 'PLATFORM_RENDERWINDOW' }
        else { $cat = 'SOURCE_OTHER' }
    }

    $records += [pscustomobject]@{
        Unit          = $rel
        Exit          = $exit
        ErrorsRaw     = $errLines.Count
        ErrorsDistinct = $distinctList.Count
        Warnings      = $warnLines.Count
        Category      = $cat
        FirstFile     = if ($first) { Get-Rel $first.File } else { '' }
        FirstLine     = if ($first) { $first.Line } else { 0 }
        FirstKind     = if ($first) { $first.Kind } else { '' }
        FirstMessage  = if ($first) { $first.Message } else { '' }
        DistinctMessages = (($distinctList | ForEach-Object { $_.Message }) -join ' || ')
        Seconds       = [math]::Round($sw.Elapsed.TotalSeconds, 2)
        Log           = $log
    }
    Write-Progress -Activity "RT64 matrix ($Pass, $Standard)" -Status "$rel" -PercentComplete (100 * $i / $scopeUnits.Count)
    "{0,3}/{1} exit={2,-2} {3,-24} {4}" -f $i, $scopeUnits.Count, $exit, $cat, $rel
}
Write-Progress -Activity "RT64 matrix" -Completed

$records | Export-Csv (Join-Path $runDir 'matrix.csv') -NoTypeInformation -Encoding UTF8

# Summary JSON so a report can be regenerated without recompiling.
$summary = [ordered]@{
    run             = $runId
    passName        = $Pass
    standard        = $Standard
    zstdOnPath      = (-not $NoZstd)
    compiler        = (& $gpp --version | Select-Object -First 1)
    rt64Root        = $Rt64Root
    plumeDir        = $PlumeDir
    rt64Head        = (& git -C $Rt64Root rev-parse HEAD)
    definitions     = $defArgs
    compileFlags    = $commonFlags
    includeOrder    = $incOrdered
    unitsTotal      = @($records).Count
    unitsPass       = @($records | Where-Object { $_.Category -eq 'PASS' }).Count
    unitsFail       = @($records | Where-Object { $_.Category -ne 'PASS' }).Count
    warningsTotal   = (@($records | Measure-Object -Property Warnings -Sum).Sum)
    byCategory      = @($records | Group-Object Category | Sort-Object Count -Descending |
                            ForEach-Object { [ordered]@{ category = $_.Name; units = $_.Count } })
    inventory       = @($inventory | Group-Object Disposition | Sort-Object Count -Descending |
                            ForEach-Object { [ordered]@{ disposition = $_.Name; units = $_.Count } })
}
$summary | ConvertTo-Json -Depth 6 | Set-Content (Join-Path $runDir 'summary.json') -Encoding UTF8

"`n[run]      $runId"
"[units]    $($summary.unitsTotal)  pass=$($summary.unitsPass)  fail=$($summary.unitsFail)  warnings=$($summary.warningsTotal)"
"[matrix]   $(Join-Path $runDir 'matrix.csv')"
"[summary]  $(Join-Path $runDir 'summary.json')"

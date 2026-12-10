<#
    M03-T04 compilation probe runner.

    Compiles one translation unit with devkitA64 for aarch64 and records the
    outcome. Used to separate three failure classes that T04 must not conflate:

      interface   - the TU fails because the plume interface differs
      dependency  - the TU fails because a third-party include is unresolvable
      platform    - the TU fails on an OS/ABI assumption of the target
      generated   - the TU fails because an offline-generated asset is absent (shader blobs)

    Read-only with respect to the source trees. Build artifacts go to out/.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('rt64','sa2')][string]$Interface,
    [Parameter(Mandatory)][string[]]$TranslationUnit,
    [string]$Rt64Root = 'C:\Users\laris\OneDrive\Dokumente\SSSV-upstream\lib\rt64',
    [string]$Sa2Plume = "$env:TEMP\sssv-research\sa2-nx\app\thirdparty\plume",
    [string]$OutDir = 'C:\Users\laris\OneDrive\Dokumente\SSSV\out\m03\t04'
)

$gpp = 'C:\devkitPro\devkitA64\bin\aarch64-none-elf-g++.exe'
if (-not (Test-Path $gpp)) { throw "devkitA64 g++ not found at $gpp" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

# Include roots. Only the plume root differs between the two probe flavours.
$commonInc = @(
    "$Rt64Root\src",
    "$Rt64Root\src\common",
    "$Rt64Root\src\render",
    "$Rt64Root\src\shared",
    "$Rt64Root\src\hle",
    "$Rt64Root\src\gbi",
    "$Rt64Root\src\preset",
    "$Rt64Root\src\contrib",
    "$Rt64Root\src\contrib\ddspp",
    "$Rt64Root\src\contrib\hlslpp\include",
    "$Rt64Root\src\contrib\xxHash",
    "$Rt64Root\src\contrib\stb",
    'C:\devkitPro\libnx\include'
)
$plumeInc = if ($Interface -eq 'sa2') { @($Sa2Plume) } else { @("$Rt64Root\src\contrib\plume") }
$incArgs = ($commonInc + $plumeInc) | ForEach-Object { @('-I', $_) } | ForEach-Object { $_ }

$records = @()
foreach ($tu in $TranslationUnit) {
    $path = if (Test-Path $tu) { $tu } else { Join-Path $Rt64Root $tu }
    if (-not (Test-Path $path)) { throw "translation unit not found: $path" }
    $name = Split-Path $path -Leaf

    $diag = & $gpp -std=gnu++20 -fsyntax-only -D__SWITCH__ -DRT_ENABLED=0 @incArgs $path 2>&1
    $code = $LASTEXITCODE

    $errors  = @($diag | Select-String -Pattern ': error:|: fatal error:')
    $fatal   = @($diag | Select-String -Pattern ': fatal error:')
    $class = if ($code -eq 0) { 'PASS' }
             elseif ($fatal | Select-String -Pattern 'No such file or directory') { 'dependency' }
             elseif ($errors | Select-String -Pattern '\.spirv\.h|\.dksh') { 'generated' }
             elseif ($errors | Select-String -Pattern 'plume_render_interface|\.rc\(') { 'interface' }
             else { 'platform/other' }

    $log = Join-Path $OutDir ("probe-{0}-{1}.log" -f $Interface, [IO.Path]::GetFileNameWithoutExtension($name))
    $diag | Set-Content -Path $log -Encoding UTF8

    $records += [pscustomobject]@{
        Interface = $Interface
        TU        = $name
        Exit      = $code
        Errors    = $errors.Count
        Fatal     = $fatal.Count
        Class     = $class
        Log       = $log
    }
    "{0,-10} {1,-40} exit={2,-3} errors={3,-3} class={4}" -f $Interface, $name, $code, $errors.Count, $class
}

$csv = Join-Path $OutDir ("probe-results-{0}.csv" -f $Interface)
$records | Export-Csv -Path $csv -NoTypeInformation -Encoding UTF8
"`n[records] $csv"

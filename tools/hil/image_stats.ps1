# Deterministic image statistics for HIL assertions.
# Uses .NET System.Drawing (present on Windows) so the harness needs no Python imaging package.
# Output: a single JSON object on stdout.

[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$Path,
    [int]$GridX = 3,
    [int]$GridY = 3,
    [int]$MaxSamples = 200000
)

$ErrorActionPreference = 'Stop'
# PowerShell 5.1 can fail to auto-load Microsoft.PowerShell.Utility when the
# parent process inherits a PowerShell 7 PSModulePath (Get-FileHash otherwise
# reports CommandNotFound). Importing explicitly makes the host oracle robust.
Import-Module Microsoft.PowerShell.Utility -ErrorAction Stop
Add-Type -AssemblyName System.Drawing

# PowerShell 5.1 writes stdout in the OEM code page; force UTF-8 so non-ASCII
# paths and JSON survive the pipe back to Python.
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
$OutputEncoding = [Console]::OutputEncoding

if ($GridX -lt 1 -or $GridY -lt 1) { throw 'GridX and GridY must be >= 1' }
if ($MaxSamples -lt 1) { throw 'MaxSamples must be >= 1' }

if (-not (Test-Path -LiteralPath $Path)) { throw "image not found: $Path" }
$item = Get-Item -LiteralPath $Path
$sha = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash

$bmp = [System.Drawing.Bitmap]::FromFile($item.FullName)
try {
    $w = $bmp.Width
    $h = $bmp.Height
    $total = [int64]$w * [int64]$h
    $step = [Math]::Max(1, [int]($total / [int64]$MaxSamples))

    $rect = New-Object System.Drawing.Rectangle(0, 0, $w, $h)
    $locked = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
        $stride = $locked.Stride
        # A negative stride means a bottom-up DIB; keep the sign for row mapping
        # but allocate and copy by magnitude.
        $absStride = [Math]::Abs($stride)
        $buf = New-Object byte[] ($absStride * $h)
        [System.Runtime.InteropServices.Marshal]::Copy($locked.Scan0, $buf, 0, $buf.Length)
    } finally {
        $bmp.UnlockBits($locked)
    }

    $cellCount = $GridX * $GridY
    $sumR = New-Object 'double[]' $cellCount
    $sumG = New-Object 'double[]' $cellCount
    $sumB = New-Object 'double[]' $cellCount
    $cellN = New-Object 'int[]' $cellCount

    $sumRAll = 0.0; $sumGAll = 0.0; $sumBAll = 0.0; $count = 0
    $dark = 0; $bright = 0
    $colors = @{}

    for ($idx = 0; $idx -lt $total; $idx += $step) {
        $y = [int][Math]::Floor($idx / $w)
        $x = [int]($idx % $w)
        $row = $y
        if ($stride -lt 0) { $row = $h - 1 - $y }
        $off = $row * $absStride + $x * 4
        $b = $buf[$off]; $g = $buf[$off + 1]; $r = $buf[$off + 2]

        $sumRAll += $r; $sumGAll += $g; $sumBAll += $b; $count++
        $lum = 0.2126 * $r + 0.7152 * $g + 0.0722 * $b
        if ($lum -lt 24) { $dark++ }
        if ($lum -gt 232) { $bright++ }

        $key = "$([int]($r/16))-$([int]($g/16))-$([int]($b/16))"
        if ($colors.ContainsKey($key)) { $colors[$key] = $colors[$key] + 1 } else { $colors[$key] = 1 }

        $gx = [int]([Math]::Floor($x * $GridX / $w))
        if ($gx -gt ($GridX - 1)) { $gx = $GridX - 1 }
        $gy = [int]([Math]::Floor($y * $GridY / $h))
        if ($gy -gt ($GridY - 1)) { $gy = $GridY - 1 }
        $cell = $gy * $GridX + $gx

        $sumR[$cell] = $sumR[$cell] + $r
        $sumG[$cell] = $sumG[$cell] + $g
        $sumB[$cell] = $sumB[$cell] + $b
        $cellN[$cell] = $cellN[$cell] + 1
    }

    $grid = @()
    for ($gy = 0; $gy -lt $GridY; $gy++) {
        $row = @()
        for ($gx = 0; $gx -lt $GridX; $gx++) {
            $cell = $gy * $GridX + $gx
            $n = $cellN[$cell]
            if ($n -lt 1) { $n = 1 }
            $row += [ordered]@{
                r = [Math]::Round($sumR[$cell] / $n, 2)
                g = [Math]::Round($sumG[$cell] / $n, 2)
                b = [Math]::Round($sumB[$cell] / $n, 2)
            }
        }
        $grid += ,$row
    }

    $top = @($colors.GetEnumerator() | Sort-Object -Property Value -Descending | Select-Object -First 5)
    $topList = @()
    foreach ($entry in $top) {
        $topList += [ordered]@{ bucket = $entry.Key; samples = $entry.Value }
    }

    $result = [ordered]@{
        path            = $item.FullName
        bytes           = $item.Length
        sha256          = $sha
        width           = $w
        height          = $h
        sampledPixels   = $count
        mean            = [ordered]@{
            r = [Math]::Round($sumRAll / $count, 2)
            g = [Math]::Round($sumGAll / $count, 2)
            b = [Math]::Round($sumBAll / $count, 2)
        }
        darkFraction    = [Math]::Round($dark / $count, 4)
        brightFraction  = [Math]::Round($bright / $count, 4)
        uniformApprox   = ($colors.Count -le 1)
        distinctColors  = $colors.Count
        topColorBuckets = $topList
        grid            = $grid
    }

    $result | ConvertTo-Json -Depth 6 -Compress
} finally {
    $bmp.Dispose()
}

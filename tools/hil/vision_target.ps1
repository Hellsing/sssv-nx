# Generate the deterministic vision/self-check target.
# Three vertical bars (red, green, blue) with a solid black band across the top.
# Used to prove, without a console, that image acquisition -> delivery -> interpretation
# works, and that the pixel oracle agrees with what a human sees.

[CmdletBinding()]
param(
    [string]$OutPath = ''
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

if (-not $OutPath) {
    $repo = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..'))
    $OutPath = Join-Path $repo 'out\hil\vision-test\vision-target.png'
}

$dir = Split-Path -Parent $OutPath
New-Item -ItemType Directory -Force -Path $dir | Out-Null

$w = 320; $h = 180
$bmp = New-Object System.Drawing.Bitmap($w, $h)
$g = [System.Drawing.Graphics]::FromImage($bmp)
try {
    $g.Clear([System.Drawing.Color]::White)
    $red   = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 220, 30, 30))
    $green = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 30, 190, 60))
    $blue  = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 40, 70, 220))
    $black = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::Black)
    $g.FillRectangle($red,   0,   0, 106, 180)
    $g.FillRectangle($green, 107, 0, 106, 180)
    $g.FillRectangle($blue,  214, 0, 106, 180)
    $g.FillRectangle($black, 0,   0, 320, 24)
} finally {
    $g.Dispose()
}

$bmp.Save($OutPath, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()

$item = Get-Item -LiteralPath $OutPath
[ordered]@{
    path   = $item.FullName
    bytes  = $item.Length
    sha256 = (Get-FileHash -LiteralPath $OutPath -Algorithm SHA256).Hash
    expect = 'three vertical bars L->R red, green, blue; black band across the top ~13% of height'
} | ConvertTo-Json -Compress

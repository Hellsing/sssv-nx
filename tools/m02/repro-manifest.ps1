param(
    [Parameter(Mandatory = $true)][string]$Path,
    [Parameter(Mandatory = $true)][string]$OutFile
)

# Deterministic recursive SHA-256 manifest: sorted paths, forward slashes,
# lowercase hashes, UTF-8 without BOM. Used by M02-T12.

$root = (Resolve-Path $Path).Path.TrimEnd('\', '/')
$files = Get-ChildItem $root -Recurse -File | Sort-Object FullName

$lines = foreach ($file in $files) {
    $relative = $file.FullName.Substring($root.Length).TrimStart('\', '/') -replace '\\', '/'
    $hash = (Get-FileHash $file.FullName -Algorithm SHA256).Hash.ToLower()
    "$hash  $relative"
}

$directory = Split-Path -Parent $OutFile
if ($directory -and -not (Test-Path $directory)) {
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
}
[System.IO.File]::WriteAllLines($OutFile, $lines)
Write-Output "files=$($files.Count) manifest=$OutFile"

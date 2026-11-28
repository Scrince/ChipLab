param(
    [Parameter(Mandatory = $true)][string]$BuildDirectory,
    [Parameter(Mandatory = $true)][string]$QtBinDirectory,
    [string]$OutputDirectory = "dist"
)
$ErrorActionPreference = "Stop"
$build = (Resolve-Path $BuildDirectory).Path
$qtBin = (Resolve-Path $QtBinDirectory).Path
$output = [IO.Path]::GetFullPath($OutputDirectory)
$exe = Join-Path $build "ChipLab.exe"
if (!(Test-Path $exe)) { throw "ChipLab.exe not found in $build" }
$diagnose = Join-Path $build "chiplab-diagnose.exe"
if (!(Test-Path $diagnose)) { throw "chiplab-diagnose.exe not found in $build" }
if (!(Test-Path (Join-Path $qtBin "windeployqt.exe"))) { throw "windeployqt.exe not found in $qtBin" }
New-Item -ItemType Directory -Force -Path $output | Out-Null
$stage = Join-Path $output "ChipLab-windows"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force -Path $stage | Out-Null
Copy-Item $exe $stage
Copy-Item $diagnose $stage
Copy-Item (Join-Path $PSScriptRoot "..\README.md") $stage
& (Join-Path $qtBin "windeployqt.exe") --release --compiler-runtime (Join-Path $stage "ChipLab.exe")
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed with exit code $LASTEXITCODE" }
& (Join-Path $qtBin "windeployqt.exe") --release --compiler-runtime --no-translations (Join-Path $stage "chiplab-diagnose.exe")
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed for chiplab-diagnose with exit code $LASTEXITCODE" }
$zip = Join-Path $output "ChipLab-windows.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zip
Write-Output $zip

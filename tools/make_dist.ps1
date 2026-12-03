# Builds the playable release: the game folder from the original discs plus our DLLs, launcher, settings and readme.
# Usage: powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1
# Writes dist\Super Taxi Driver\ and dist\SuperTaxiDriver-Revived.zip. Needs the disc zips in source\ (see
# tools\build.py), Python 3 with Pillow, 7-Zip, ffmpeg and Visual Studio 2022 (C++).
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $root "dist"
$game = Join-Path $dist "Super Taxi Driver"
$zip = Join-Path $dist "SuperTaxiDriver-Revived.zip"
$bin = Join-Path $root "wrapper\build\ddraw\Release"
$sevenZip = "$env:ProgramFiles\7-Zip\7z.exe"
if (-not (Test-Path $sevenZip)) { throw "7-Zip not found: $sevenZip" }

& (Join-Path $root "build.bat")
if ($LASTEXITCODE) { throw "build failed" }

Remove-Item $dist -Recurse -Force -ErrorAction SilentlyContinue
python (Join-Path $root "tools\build.py") --out $game
if ($LASTEXITCODE) { throw "tools\build.py failed" }

foreach ($f in "ddraw.dll", "d3drm.dll", "SuperTaxiDriver.exe") { Copy-Item (Join-Path $bin $f) $game }
Copy-Item (Join-Path $root "wrapper\SuperTaxiRevived.ini") $game
Copy-Item (Join-Path $root "docs\README-Revived.txt") $game

& $sevenZip a -tzip -mx=7 $zip $game | Out-Null
if ($LASTEXITCODE) { throw "zip failed" }
Write-Output "$zip ($([math]::Round((Get-Item $zip).Length / 1MB)) MB)"

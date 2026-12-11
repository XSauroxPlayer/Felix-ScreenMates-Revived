# Builds the playable release: the original BRISCOLA.EXE plus our winmm.dll, settings and readme.
# Usage: powershell -ExecutionPolicy Bypass -File tools/make_dist.ps1 [-Exe "path\to\BRISCOLA.EXE"]
# Writes dist\Felix ScreenMates\ and dist\Felix-ScreenMates-Revived.zip. Needs 7-Zip, Python 3 and Visual Studio 2022.
param([string]$Exe = "")
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $root "dist"
$game = Join-Path $dist "Felix ScreenMates"
$zip = Join-Path $dist "Felix-ScreenMates-Revived.zip"
$sevenZip = "$env:ProgramFiles\7-Zip\7z.exe"
if (-not (Test-Path $sevenZip)) { throw "7-Zip not found: $sevenZip" }
if (-not $Exe) { $Exe = Join-Path $root "BRISCOLA.EXE" }

& (Join-Path $root "build.bat")
if ($LASTEXITCODE) { throw "build failed" }

Remove-Item $dist -Recurse -Force -ErrorAction SilentlyContinue
python -I (Join-Path $root "tools\build.py") --exe $Exe --out $game
if ($LASTEXITCODE) { throw "building the game folder failed" }
Copy-Item (Join-Path $root "docs\README-Revived.txt") $game
foreach ($f in "BRISCOLA.EXE", "winmm.dll", "FelixScreenMates.ini", "README-Revived.txt") {
    if (-not (Test-Path (Join-Path $game $f))) { throw "missing $f in $game" }
}

& $sevenZip a -tzip -mx=9 $zip $game | Out-Null
if ($LASTEXITCODE) { throw "zip failed" }
$hash = (Get-FileHash $zip -Algorithm SHA256).Hash
Write-Output "$zip ($([math]::Round((Get-Item $zip).Length / 1KB)) KB), SHA-256 $hash"

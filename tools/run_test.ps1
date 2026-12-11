# Runs the mate from game/ on a hidden desktop of its own (tools/deskrun.c): nothing appears on the user's screen
# and the mouse and keyboard are untouched. Our DLL writes frames of what the user would see to game\shots
# (FELIX_SHOTS), the log goes to game\felix_log.txt; both are printed or listed at the end.
# Usage: powershell -File tools/run_test.ps1 [-Seconds 20] [-ShotsEvery 1000] [-LogLevel 2] [-Scale 2]
#        [-Window "x y w h"] [-Actions "5:rclick CHsmate;7:key DTpopmenu 27"] [-WinShots 0]
# -Window: a captioned window on the test desktop for the mate to stand on (physical pixels).
# -Actions: messages posted to the mate's windows (see tools/deskrun.c). -WinShots n: PrintWindow every n s.
param([int]$Seconds = 20, [int]$ShotsEvery = 1000, [int]$LogLevel = 2, [string]$Scale = "", [string]$Window = "",
      [string]$Actions = "", [int]$WinShots = 0)

$root = Split-Path -Parent $PSScriptRoot
$game = Join-Path $root "game"
$deskrun = Join-Path $root "wrapper\build\Release\deskrun.exe"
$out = Join-Path $root "logs"
New-Item -ItemType Directory -Force $out | Out-Null
if (Get-Process BRISCOLA -ErrorAction SilentlyContinue) { Write-Error "BRISCOLA.EXE is already running"; exit 1 }

Remove-Item (Join-Path $game "shots") -Recurse -ErrorAction SilentlyContinue
$env:FELIX_LOG_LEVEL = $LogLevel
$env:FELIX_SHOTS = $ShotsEvery
$env:DESKRUN_WINDOW = $Window
$env:DESKRUN_ACTIONS = $Actions
$ini = Join-Path $game "FelixScreenMates.ini"
$iniBackup = $null
if ($Scale) {
    $iniBackup = Get-Content $ini -Raw
    (Get-Content $ini) -replace '^Scale=.*', "Scale=$Scale" | Set-Content $ini
}
Remove-Item (Join-Path $out "win_*.bmp") -ErrorAction SilentlyContinue
& $deskrun $Seconds $WinShots $out (Join-Path $game "BRISCOLA.EXE")
"exit code $LASTEXITCODE"
if ($iniBackup) { Set-Content $ini $iniBackup -NoNewline }
"--- felix_log.txt"
Get-Content (Join-Path $game "felix_log.txt") -Tail 60
"--- shots"
Get-ChildItem (Join-Path $game "shots") -ErrorAction SilentlyContinue | Measure-Object | Select-Object -ExpandProperty Count

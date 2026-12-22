# For testing: makes the download zip, removes the installed mod and installs the zip as a player would by
# unzipping it, then checks that the mod loads. Waits for the game to close first and backs up the slopes.
#   -Build   run build.bat first
#   -Launch  start the game through Steam afterwards
#   -Game    the game folder, if Steam cannot find it
param([string]$Game, [switch]$Build, [switch]$Launch)
$ErrorActionPreference = 'Stop'

if ($Build) {
    & cmd /c "`"$PSScriptRoot\build.bat`""
    if ($LASTEXITCODE) { throw 'The build failed.' }
}
$zip = & "$PSScriptRoot\package.ps1"

if (-not $Game) {
    $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam').SteamPath
    $Game = Select-String -Path "$steam\steamapps\libraryfolders.vdf" -Pattern '"path"\s+"(.+)"' |
        ForEach-Object { $_.Matches[0].Groups[1].Value.Replace('\\', '\') + '\steamapps\common\Dirt Town' } |
        Where-Object { Test-Path "$_\dirttown.exe" } | Select-Object -First 1
}
if (-not $Game -or -not (Test-Path "$Game\dirttown.exe")) { throw 'Dirt Town was not found. Pass its folder with -Game.' }

if (Get-Process dirttown -ErrorAction SilentlyContinue) {
    Write-Host 'Waiting for Dirt Town to close... (Ctrl+C to stop)'
    while (Get-Process dirttown -ErrorAction SilentlyContinue) { Start-Sleep -Milliseconds 500 }
}

# Back up the slopes in case a new build mangles them, keeping the last five.
$slopes = "$Game\mod_configs\road_stakes_slopes.txt"
if (Test-Path $slopes) {
    $backups = "$Game\mod_configs\road_stakes_backups"
    New-Item -ItemType Directory -Force $backups | Out-Null
    Copy-Item $slopes "$backups\slopes $(Get-Date -Format 'yyyy-MM-dd HHmmss').txt"
    Get-ChildItem $backups -Filter 'slopes *.txt' | Sort-Object Name -Descending | Select-Object -Skip 5 | Remove-Item
}

$unzipped = Join-Path $env:TEMP "RoadStakes-$([guid]::NewGuid())"
Expand-Archive $zip $unzipped
try {
    # The old version goes. mod_configs, with the settings and slopes, stays.
    Remove-Item "$Game\version.dll", "$Game\mods\road_stakes" -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force "$Game\mods\road_stakes", "$Game\mod_configs" | Out-Null
    Copy-Item "$unzipped\version.dll" "$Game\"
    Copy-Item "$unzipped\mods\road_stakes\*" "$Game\mods\road_stakes\"
    if (-not (Test-Path "$Game\mod_configs\road_stakes.ini")) { Copy-Item "$unzipped\mod_configs\road_stakes.ini" "$Game\mod_configs\" }
    "Road Stakes is installed in $Game"
}
finally { Remove-Item $unzipped -Recurse -Force }

# The game's version check loads the mod and exits, without starting the game.
$check = Start-Process "$Game\dirttown.exe" -ArgumentList '--version' -WorkingDirectory $Game -WindowStyle Hidden -PassThru
if (-not $check.WaitForExit(30000)) { $check.Kill(); throw 'The game did not finish its version check.' }
$log = Get-Content "$Game\mods\road_stakes\test.log" -ErrorAction SilentlyContinue
if ($log -and $log[-1] -match 'ready$') { "$(Split-Path $zip -Leaf) loads: $(@($log | Select-String 'hook at').Count) hooks in." }
else {
    $log
    throw "$(Split-Path $zip -Leaf) did not load. The log is above."
}

if ($Launch) { Start-Process 'steam://rungameid/5275590' }

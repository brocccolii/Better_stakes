# For testing: makes the download zip and installs it as a player would, in place of mods\road_stakes, then checks
# that the mod loads. The game folder's loader, normally the Dirt Town Mod Loader, stays. Waits for the game to
# close first and backs up the slopes.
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
$Game = (Resolve-Path $Game).Path.TrimEnd('\')
if (-not (Test-Path "$Game\version.dll")) { throw 'There is no loader in the game folder. Install the Dirt Town Mod Loader first.' }

# Only this folder's game counts, so a copy can be tested while the game runs.
function Test-GameRunning {
    [bool](Get-Process dirttown -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -and $_.Path.StartsWith("$Game\", [StringComparison]::OrdinalIgnoreCase) })
}
if (Test-GameRunning) {
    Write-Host 'Waiting for Dirt Town to close... (Ctrl+C to stop)'
    while (Test-GameRunning) { Start-Sleep -Milliseconds 500 }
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
    Remove-Item "$Game\mods\road_stakes" -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force "$Game\mods" | Out-Null
    Copy-Item "$unzipped\mods\road_stakes" "$Game\mods\" -Recurse
    "Road Stakes is installed in $Game"
}
finally { Remove-Item $unzipped -Recurse -Force }

# The game's version check loads the mod and exits, without starting the game. The Mod Loader logs to
# mods\modloader.log, the stand-in loader from loader\ to mods\road_stakes\test.log.
$started = Get-Date
$check = Start-Process "$Game\dirttown.exe" -ArgumentList '--version' -WorkingDirectory $Game -WindowStyle Hidden -PassThru
if (-not $check.WaitForExit(30000)) { $check.Kill(); throw 'The game did not finish its version check.' }
$log = "$Game\mods\modloader.log", "$Game\mods\road_stakes\test.log" |
    Where-Object { (Test-Path $_) -and (Get-Item $_).LastWriteTime -ge $started } | Select-Object -First 1
$lines = if ($log) { @(Get-Content $log) } else { @() }
if ($lines | Select-String 'road_stakes: ready') {
    "$(Split-Path $zip -Leaf) loads: $(@($lines | Select-String 'road_stakes: (hooked the call|hook at)').Count) hooks in."
} else {
    $lines | Select-String 'road_stakes|skipped|refused'
    throw "$(Split-Path $zip -Leaf) did not load. Its lines from the loader's log are above."
}

if ($Launch) { Start-Process 'steam://rungameid/5275590' }

# Installs Road Stakes from this unzipped folder: removes the old version from the game folder and copies
# in the new files. Settings and slopes in mod_configs are kept. Run it with "Install Road Stakes.bat".
param([string]$Game)
$ErrorActionPreference = 'Stop'
$from = $PSScriptRoot

if (-not $Game) {
    $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam').SteamPath
    $Game = Select-String -Path "$steam\steamapps\libraryfolders.vdf" -Pattern '"path"\s+"(.+)"' |
        ForEach-Object { $_.Matches[0].Groups[1].Value.Replace('\\', '\') + '\steamapps\common\Dirt Town' } |
        Where-Object { Test-Path "$_\dirttown.exe" } | Select-Object -First 1
}
if (-not $Game -or -not (Test-Path "$Game\dirttown.exe")) { throw 'Dirt Town was not found. Run this with -Game "<the folder with dirttown.exe>".' }
if (-not (Test-Path "$from\mods\road_stakes\road_stakes.dll")) { throw 'Run this from the unzipped Road Stakes folder.' }
if ((Resolve-Path $from).Path.TrimEnd('\') -eq (Resolve-Path $Game).Path.TrimEnd('\')) { throw 'Unzip Road Stakes somewhere else, not into the game folder, then run this again.' }
if (Get-Process dirttown -ErrorAction SilentlyContinue) { throw 'Close Dirt Town first, then run this again.' }

# The old version. mod_configs, with the settings and slopes, stays.
Remove-Item "$Game\version.dll", "$Game\mods\road_stakes" -Recurse -Force -ErrorAction SilentlyContinue

New-Item -ItemType Directory -Force "$Game\mods\road_stakes", "$Game\mod_configs" | Out-Null
Copy-Item "$from\version.dll" "$Game\"
Copy-Item "$from\mods\road_stakes\*" "$Game\mods\road_stakes\"
if (-not (Test-Path "$Game\mod_configs\road_stakes.ini")) { Copy-Item "$from\mod_configs\road_stakes.ini" "$Game\mod_configs\" }
"Road Stakes is installed in $Game"

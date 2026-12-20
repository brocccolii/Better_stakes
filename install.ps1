# Copies the built mod and the test loader into the game folder. Close the game first.
# Finds the game through Steam; pass -Game "<folder>" if it is somewhere else.
param([string]$Game)
$ErrorActionPreference = 'Stop'
if (-not $Game) {
    $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam').SteamPath
    $Game = Select-String -Path "$steam\steamapps\libraryfolders.vdf" -Pattern '"path"\s+"(.+)"' |
        ForEach-Object { $_.Matches[0].Groups[1].Value.Replace('\\', '\') + '\steamapps\common\Dirt Town' } |
        Where-Object { Test-Path "$_\dirttown.exe" } | Select-Object -First 1
}
if (-not $Game -or -not (Test-Path "$Game\dirttown.exe")) { throw 'Dirt Town was not found. Pass its folder with -Game.' }
$Game = (Resolve-Path $Game).Path.TrimEnd('\')
$running = Get-Process dirttown -ErrorAction SilentlyContinue |
    Where-Object { $_.Path -and $_.Path.StartsWith("$Game\", [StringComparison]::OrdinalIgnoreCase) }
if ($running) { throw 'Dirt Town is running. Close it, then run this again.' }
New-Item -ItemType Directory -Force "$Game\mods\road_stakes", "$Game\mod_configs" | Out-Null
Copy-Item "$PSScriptRoot\build\road_stakes.dll", "$PSScriptRoot\mod\mod.toml" "$Game\mods\road_stakes\"
if (-not (Test-Path "$Game\mod_configs\road_stakes.ini")) { Copy-Item "$PSScriptRoot\mod\road_stakes.ini" "$Game\mod_configs\" }
Copy-Item "$PSScriptRoot\build\version.dll" "$Game\"
"Road Stakes installed in $Game"

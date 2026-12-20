# For testing: waits for Dirt Town to close, removes the installed mod, installs the latest build and
# checks that it loads. Settings and slopes in mod_configs are kept, and the slopes are backed up first.
#   -Build   run build.bat first
#   -Launch  start the game through Steam afterwards
#   -Game    the game folder, if Steam cannot find it
param([string]$Game, [switch]$Build, [switch]$Launch)
$ErrorActionPreference = 'Stop'

if ($Build) {
    & cmd /c "`"$PSScriptRoot\build.bat`""
    if ($LASTEXITCODE) { throw 'The build failed.' }
}
foreach ($file in 'build\road_stakes.dll', 'build\version.dll') {
    if (-not (Test-Path "$PSScriptRoot\$file")) { throw "Missing $file. Run build.bat first, or pass -Build." }
}

if (-not $Game) {
    $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam').SteamPath
    $Game = Select-String -Path "$steam\steamapps\libraryfolders.vdf" -Pattern '"path"\s+"(.+)"' |
        ForEach-Object { $_.Matches[0].Groups[1].Value.Replace('\\', '\') + '\steamapps\common\Dirt Town' } |
        Where-Object { Test-Path "$_\dirttown.exe" } | Select-Object -First 1
}
if (-not $Game -or -not (Test-Path "$Game\dirttown.exe")) { throw 'Dirt Town was not found. Pass its folder with -Game.' }
$Game = (Resolve-Path $Game).Path.TrimEnd('\')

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

# Remove the old mod. A version.dll that is not this mod's loader, such as the Dirt Town Mod
# Loader, is set aside rather than deleted.
$loader = "$Game\version.dll"
if (Test-Path $loader) {
    $ours = [Text.Encoding]::Unicode.GetString([IO.File]::ReadAllBytes($loader)).Contains('road_stakes.dll')
    if ($ours) { Remove-Item $loader -Force }
    else {
        Move-Item $loader "$Game\version.dll.other" -Force
        Write-Host 'Another version.dll was set aside as version.dll.other.'
    }
}
if (Test-Path "$Game\mods\road_stakes") { Remove-Item "$Game\mods\road_stakes" -Recurse -Force }

& "$PSScriptRoot\install.ps1" -Game $Game

# The game's version check loads the mod and exits, without starting the game.
$check = Start-Process "$Game\dirttown.exe" -ArgumentList '--version' -WorkingDirectory $Game -WindowStyle Hidden -PassThru
if (-not $check.WaitForExit(30000)) { $check.Kill(); throw 'The game did not finish its version check.' }
$log = Get-Content "$Game\mods\road_stakes\test.log" -ErrorAction SilentlyContinue
$version = (Select-String -Path "$PSScriptRoot\mod\mod.toml" -Pattern '^version = "(.+)"').Matches[0].Groups[1].Value
if ($log -and $log[-1] -match 'ready$') { "Road Stakes $version loads: $(@($log | Select-String 'hook at').Count) hooks in." }
else {
    $log
    throw "Road Stakes $version did not load. The log is above."
}

if ($Launch) { Start-Process 'steam://rungameid/5275590' }

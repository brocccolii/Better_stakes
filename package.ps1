# Builds the download that players unzip into the Dirt Town folder: dist\RoadStakes-<version>.zip.
# Run build.bat first. The same zip goes on GitHub releases and Nexus Mods.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$root = $PSScriptRoot
$version = (Select-String -Path "$root\mod\mod.toml" -Pattern '^version = "(.+)"').Matches[0].Groups[1].Value
$files = [ordered]@{
    'Install Road Stakes.bat'                = 'mod\Install Road Stakes.bat'
    'Install Road Stakes.ps1'                = 'mod\Install Road Stakes.ps1'
    'version.dll'                            = 'build\version.dll'
    'mods/road_stakes/road_stakes.dll'       = 'build\road_stakes.dll'
    'mods/road_stakes/mod.toml'              = 'mod\mod.toml'
    'mod_configs/road_stakes.ini'            = 'mod\road_stakes.ini'
    'mods/road_stakes/README.md'             = 'README.md'
    'mods/road_stakes/LICENSE.txt'           = 'LICENSE'
    'mods/road_stakes/modloader-LICENSE.txt' = 'third_party\modloader-LICENSE.txt'
}
foreach ($from in $files.Values) { if (-not (Test-Path "$root\$from")) { throw "Missing $from. Run build.bat first." } }
New-Item -ItemType Directory -Force "$root\dist" | Out-Null
$zip = "$root\dist\RoadStakes-$version.zip"
if (Test-Path $zip) { Remove-Item $zip }
# Forward slashes in the entry names, which Windows PowerShell's Compress-Archive does not write.
$archive = [System.IO.Compression.ZipFile]::Open($zip, 'Create')
try {
    foreach ($entry in $files.GetEnumerator()) {
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, "$root\$($entry.Value)", $entry.Key, 'Optimal') | Out-Null
    }
} finally { $archive.Dispose() }
$zip

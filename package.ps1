# Builds the download that players unzip into the Dirt Town folder, beside the Dirt Town Mod Loader:
# dist\RoadStakes-<version>.zip. Run build.bat first. The same zip goes on GitHub releases and Nexus Mods.
# The licenses go in docs\: the Mod Loader takes any other file in a mod's folder for a game file to replace.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$root = $PSScriptRoot
$version = (Select-String -Path "$root\mod\mod.toml" -Pattern '^version = "(.+)"').Matches[0].Groups[1].Value
$files = [ordered]@{
    'mods/road_stakes/road_stakes.dll'            = 'build\road_stakes.dll'
    'mods/road_stakes/mod.toml'                   = 'mod\mod.toml'
    'mods/road_stakes/README.md'                  = 'README.md'
    'mods/road_stakes/docs/LICENSE.txt'           = 'LICENSE'
    'mods/road_stakes/docs/modloader-LICENSE.txt' = 'third_party\modloader-LICENSE.txt'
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

# Road Stakes

A Dirt Town mod that gives ROAD grade stakes rounded corners, side slopes and hill curves. The grid and the
dozer's grade hold follow the new shape.

- **Corners** curve through the stake instead of kinking at it.
- **Slope** tilts the road to one side or crowns it, set at each stake, and blends from stake to stake.
- **Hill curve** rounds off crests and dips, or steepens a ramp for the face of a jump. Each side of a stake has its
  own.

Corners on every ROAD group are rounded to 15 m unless you change `corner radius`. Slopes and hill curves do nothing
until you set them, and PAD stakes work as they do in the base game.

## Install

Needs Windows, Dirt Town Steam build 27535554 (the game's main menu shows it as `8bc760ee0dcf`) and
[Dirt Town Mod Loader](https://github.com/veilednet/DirtTownModLoader/releases/latest) 4.1.0 or newer.

1. Close the game and back up your saves.
2. In Steam, right-click Dirt Town > Manage > Browse local files.
3. If you do not have the Mod Loader yet, unzip it into that folder, so that its `version.dll` is next to
   `dirttown.exe`.
4. Download `RoadStakes-0.8.zip` from the [latest release](https://github.com/brocccolii/Better_stakes/releases/latest)
   and unzip it into the same folder, so that you have `mods\road_stakes`.
5. Start the game. The main menu says "Mod Loader active" with the number of mods installed.

To update, delete `mods\road_stakes` and unzip the new version. Your settings and slopes in `mod_configs` stay, and
the Mod Loader adds any new settings to your `road_stakes.ini` by itself.

Coming from a Road Stakes download that had its own `version.dll`? That was a stand-in loader. Put the Mod Loader's
`version.dll` in its place, and delete `mods\road_stakes` before unzipping.

To turn the mod off, rename its folder to `mods\_road_stakes`. To remove it, delete `mods\road_stakes` and the
`road_stakes` files in `mod_configs`.

If something goes wrong, `mods\modloader.log` says whether Road Stakes loaded: look for `road_stakes: ready`.

## Keys

Open a ROAD stake's card (F), then:

| Key | Does |
|---|---|
| `[` / `]` | Lean the road to your left or right |
| `\` | Switch between tilt and crown |
| `,` / `.` | Sharper or smoother slope changes |
| `PageDown` / `PageUp` | Hill curve on the side of the stake you face, -200% to 200% |
| `Shift` + any of these | Change the whole road |
| `Ctrl` + scroll wheel | Change any stake's height in 0.2 m steps instead of 0.02 m (`fast height step` in the ini) |

Rebind them on the game's Controls page, under ON FOOT. Keyboard and mouse only.

For a jump, put one stake at the foot of the ramp and a higher one at the lip. Face back down the ramp from the lip and
take its hill curve below 0. To roll smoothly down the far side instead of dropping off, turn round and set that side
above 0, and curve the stake at the bottom too. Above 0 rounds the road off; below 0 steepens it toward the stake.

Corner radius, road width and the Ctrl + scroll step are in `mod_configs\road_stakes.ini`, which the Mod Loader writes
the first time the game starts with the mod. Changes apply the next time you change a stake.

## Good to know

- A game update turns the mod off until both the Mod Loader and Road Stakes support the new build. The game itself
  keeps working.
- Slopes and hill curves are kept in `mod_configs\road_stakes_slopes.txt`, not in your saves, so loading an older save
  does not undo them.
- In co-op, every player needs the Mod Loader and Road Stakes. Slopes and curves are shared with the others as you set them, and a player
  who joins gets them all. Corner radius and road width come from each player's own `road_stakes.ini`, so keep those
  the same.

## Building

Needs Visual Studio 2022 or newer with the C++ workload, and the Mod Loader in the game folder.

    powershell -ExecutionPolicy Bypass -File reinstall.ps1 -Build

`reinstall.ps1 -Build` runs `build.bat`, makes the download zip in `dist/` with `package.ps1`, replaces the installed
`mods\road_stakes` with it and checks in the log that it loads. It waits for the game to close first and backs up your
slopes. Add `-Launch` to start the game afterwards.

`loader/` is a stand-in for the Mod Loader that loads only this mod, for testing on a game build the Mod Loader does
not support yet. `build.bat` builds it as `build\version.dll`.

How the mod hooks into the game is in [docs/game-notes.md](docs/game-notes.md).

## License

[MIT](LICENSE). `third_party/modloader.h` is from
[DirtTownModLoader](https://github.com/veilednet/DirtTownModLoader), also under MIT.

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

Needs Windows and Dirt Town Steam build 27535554. The game's main menu shows it as `8bc760ee0dcf`.

1. Close the game and back up your saves.
2. Download `RoadStakes-0.9.zip` from the [latest release](https://github.com/brocccolii/Better_stakes/releases/latest).
3. In Steam, right-click Dirt Town > Manage > Browse local files.
4. Unzip into that folder, so that `version.dll` is next to `dirttown.exe`.

To update, unzip the new version over the old one. If Windows asks about `mod_configs\road_stakes.ini`, keep yours if
you have changed it. Your slopes are not in the zip, so they stay.

**If you use the [community mod loader](https://github.com/veilednet/DirtTownModLoader)**, its file is also called
`version.dll`, and only one of the two can be installed. Version 4.0.6 does not support this game build and will not
run Road Stakes on it, so the download comes with a small loader that runs this mod and nothing else. Keep a copy of
the community loader's file if you replace it. Once it supports this build, Road Stakes should run on it instead.

To turn the mod off, delete `version.dll`. To remove it, also delete `mods\road_stakes` and the `road_stakes` files in
`mod_configs`.

If something goes wrong, `mods\road_stakes\test.log` says whether the mod loaded.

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

Rebind them under Road Stakes on the game's Controls page. Keyboard and mouse only.

For a jump, put one stake at the foot of the ramp and a higher one at the lip. Face back down the ramp from the lip and
take its hill curve below 0. To roll smoothly down the far side instead of dropping off, turn round and set that side
above 0, and curve the stake at the bottom too. Above 0 rounds the road off; below 0 steepens it toward the stake.

Corner radius and road width are in `mod_configs\road_stakes.ini`.

## Good to know

- A game update turns the mod off until it is updated too. The game itself keeps working.
- Slopes and hill curves are kept in `mod_configs\road_stakes_slopes.txt`, not in your saves, so loading an older save
  does not undo them.
- In co-op, every player needs the mod. Slopes and curves are shared with the others as you set them, and a player
  who joins gets them all. Corner radius and road width come from each player's own `road_stakes.ini`, so keep those
  the same.

## Building

Needs Visual Studio 2022 or newer with the C++ workload.

    powershell -ExecutionPolicy Bypass -File reinstall.ps1 -Build

`reinstall.ps1 -Build` runs `build.bat`, makes the download zip in `dist/` with `package.ps1`, removes the installed
mod, installs the zip and checks that it loads. It waits for the game to close first and backs up your slopes.
Add `-Launch` to start the game afterwards.

How the mod hooks into the game is in [docs/game-notes.md](docs/game-notes.md).

## License

[MIT](LICENSE). `third_party/modloader.h` is from
[DirtTownModLoader](https://github.com/veilednet/DirtTownModLoader), also under MIT.

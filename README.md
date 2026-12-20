# Road Stakes

A Dirt Town mod that gives ROAD grade stakes rounded corners, side slopes and hill curves. The grid and the
dozer's grade hold follow the new shape.

- **Corners** curve through the stake instead of kinking at it.
- **Slope** tilts the road to one side or crowns it, set at each stake, and blends from stake to stake.
- **Hill curve** rounds off crests and dips, or steepens a ramp for the face of a jump.

PAD stakes and roads you have not changed work as they do in the base game.

## Keys

Open a ROAD stake's card (F), then:

| Key | Does |
|---|---|
| `[` / `]` | Lean the road to your left or right |
| `\` | Switch between tilt and crown |
| `,` / `.` | Sharper or smoother slope changes |
| `PageDown` / `PageUp` | Hill curve, -200% to 200% |
| `Shift` + any of these | Change the whole road |

Rebind them under Road Stakes on the game's Controls page. Keyboard and mouse only.

For a jump, put one stake at the foot of the ramp and a higher one at the lip, then take the lip's hill curve below 0.

Corner radius and road width are in `mod_configs\road_stakes.ini`.

## Game version

Made for Steam build 27535554 (`8bc760ee0dcf`). On any other build the mod turns itself off.

Slopes are kept in `mod_configs\road_stakes_slopes.txt`, not in your saves. Co-op is untested: other players do not
see your slopes.

## Building

Needs Visual Studio 2022 or newer with the C++ workload.

    build.bat
    powershell -ExecutionPolicy Bypass -File install.ps1

`install.ps1` also installs `version.dll`, a small test loader that only loads this mod. It takes the place of the
[community mod loader](https://github.com/veilednet/DirtTownModLoader), so use one or the other. Delete `version.dll`
from the game folder to turn the mod off.

How the mod hooks into the game is in [docs/game-notes.md](docs/game-notes.md).

## Credits

`third_party/modloader.h` is from DirtTownModLoader, under the MIT licence.

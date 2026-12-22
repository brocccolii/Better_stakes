# Grade sticks inside Dirt Town

Read from a disassembly of `dirttown.exe`, Steam build 27535554 (PE timestamp `6b26da3e`).
Addresses are RVAs and change with every game build.

## Data

| What | Where | Layout |
|---|---|---|
| Groups | state + `0x1650` | 8 groups, `0x20` bytes each: mode byte `+0`, next stick id `+4`, stick pointer `+8`, count `+0x10`, capacity `+0x18` |
| Stick | in a group | `0x18` bytes: x `+0`, z `+4`, mark height `+8`, base height `+0xc`, steps `+0x10`, id `+0x14`; at most 256 a group |
| Derived surface | state + `0x1750` | 8 entries, `0x60` bytes each: triangles `+0`, neighbours `+0x18`, outline edges `+0x30`, road order `+0x48` (count `+0x50`) |
| Settings | state + `0x1a7c` | height step `+0`, minimum stick spacing `+0x1c` |

Mode byte 0 is PAD, 1 is ROAD. The game's own build ID for this exe is `8bc760ee0dcf`.

## Functions

| RVA | Does |
|---|---|
| `58b740` | Checks a stick edit and returns the refusal text |
| `58ba60` | Applies a stick edit |
| `11c4d90` | Rebuilds one group's derived surface (calls `588810`) |
| `588810` | Builds triangles or road order from the sticks |
| `5861d0` | Target height at x, z for one group |
| `58b540` | Wraps `5861d0`; also returns slopes by sampling 0.125 m either side |
| `d2b770` | Blade error: samples `58b540` at the blade's centre and both ends |
| `58c760` | Lays out the grid lines in plan; called from `11ca4b0`, which appears to get heights through `58b540` |
| `12bf690` | Builds the grade stick card: strings at `+8`, `+0x28` (height), `+0x48` (cut/fill), `+0x80`; called from `12c1968` every frame it is drawn |
| `1cfa9f0`, `1cfa970` | The game's `operator new` and `operator delete` |

The stick being adjusted: group at state + `0x1b24` (-1 for none), id at `+0x1b28`.
Writing -1 to state + `0x16e1c` (the group the grid was laid for) has the grid laid again.

## Hooks

- Hook the calls to `5861d0` for ROAD groups and answer from `RoadProfile`. Call the original when both features are off.
- Hook the call to `58c760` (at `11ca76b`) so the drawn lines follow the rounded centre line.
- Hook the call to `12bf690` to show the slope on the card and read the slope keys while a ROAD stick is adjusted.
- Slopes are per stick, in `mod_configs\road_stakes_slopes.txt`, keyed by group, id and exact position. Sticks without one take it from their neighbours on the road. Changing one stick also writes down the others' current slopes, so they stay put. Between sticks the slope follows an S-curve; each stick's smoothness sets how much of its half of the way the change takes.
- Each side of a stick has its own hill curve, kept in road order and swapped when the game reverses the road. The curve keys work on the side the player faces. A stick's hill curve (0 by default) replaces the game's height along the road only on the runs beside it. Curves run from -200 to 200: past 100 a free end steepens up to three times the straight climb, and below 0 the climb steepens toward the stick itself. Sharp ends are left free, so a ramp from a curved foot keeps steepening to a sharp lip.
- Hook the call to `12c18f0` (at `97af08`), which draws the card and returns its top edge, to draw the key panel above it. `src/panel.cpp` lists the ImGui functions it uses; they change with every game build.
- Hook the call to `350a0` (at `94ea1d`), which lists the machine mods' controls, to add an item with the mod's own. The game then shows them on its Controls page, rebinds them and saves them in `bindings.toml` as `[mod.road_stakes.*]`.
- Hook the stick height key's read (`10b90` at `97ad6d`), which runs every frame on foot, for the bindings and the keyboard state. The mod's keys are read there, from the game's own binding entries (`b2a0`).
- The Controls page draws only the ten headings listed at `1e4cd00`; a row with any other heading is not shown. The mod uses ON FOOT.
- Hook the scroll wheel's call to `11c62f0` (at `970d91`), which moves the adjusted stick's height mark by whole steps of the height step at state + `0x1a7c`. With the faster height key held, the steps are multiplied. The arrow keys call it from `980a48` and `980cd0`, which are left alone.
- `]` leans the road to the player's right: the aim direction is at state + `0x24a00`.
- Keep the mod's settings out of the stick records, so saves and the co-op stream keep the game's own format.

## Found while testing

- ROAD heights have no width limit: every x, z gets an answer.
- The game softens heights near road sticks (up to 2.6 cm on a 5 % ramp). The mod asks the game for the height along the road, so it keeps that.
- Grid cross lines are spaced by distance along the road order, so a finely divided curve draws correctly.

## Co-op

The game links every pair of players with Steam's connection API (`ISteamNetworkingSockets`) and never uses Steam's message API. `src/sync.cpp` replaces four of the game's imported Steam calls: `ConnectP2P`, `AcceptConnection` and `CloseConnection` to learn the players' Steam IDs, and `RunCallbacks` (called from `12825e0`) to poll. Slopes go out through `ISteamNetworkingMessages` on channel `0x5253`, and sessions are only accepted from players the game is linked to. Each stick's record carries the time it was set, so the newest wins; a joiner gets everything twice, 2 and 10 seconds after linking.

## Mod Loader

Road Stakes runs on Dirt Town Mod Loader 4.1.0 or newer, the first to support this build. 4.1.1 was tested on
December 21, 2026, solo and in two-player co-op. The Mod Loader takes every file in a mod's folder for a game file to
replace, except `mod.toml`, a README, DLLs and the `docs/` folder, so the licenses go in `docs/`. It writes
`mod_configs\road_stakes.ini` from the `[[setting]]` rows in `mod.toml` and adds new rows to an existing file, so the
ini is not shipped. It logs to `mods\modloader.log`.

`loader/` is a stand-in that loads only this mod, for a game build the Mod Loader does not support yet. It logs to
`mods\road_stakes\test.log`.

## Open

- Co-op sharing worked in two-player tests on December 20 and 21, 2026. Three or more players are untested.

## Build and test

`build.bat` builds everything into `build/`. Then run `build\road_profile_test.exe` and
`build\game_code_test.exe "<game folder>\dirttown.exe" build\grid.svg`.

The second runs the hooks on the real functions in a mapped copy of the exe, without starting the game.

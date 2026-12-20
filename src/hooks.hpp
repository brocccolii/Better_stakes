// Connects RoadProfile to Dirt Town's grade sticks. Addresses: docs/game-notes.md.
#pragma once
#include "../third_party/modloader.h"
#include "slopes.hpp"

namespace stakes {
constexpr const char* kMod = "road_stakes";
constexpr const char* kGameId = "8bc760ee0dcf";  // Steam build 27535554

// Hooks every call or leaves the game's behaviour alone. Returns whether the mod is active.
// Slopes set in game are kept in slopes_file.
bool install(const MLApi* api, std::wstring slopes_file);
void reload_settings();
}

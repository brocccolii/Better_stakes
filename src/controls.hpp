// The mod's keys, listed under "Road Stakes" on the game's own Controls page. The game draws the
// page, rebinds the keys and saves them with the player's other bindings.
#pragma once
#include "../third_party/modloader.h"
#include <string>

namespace stakes::controls {

enum Control { Lean, LeanKind, Smoothness, Curve, WholeRoad, FastHeight, Count };

bool install(const MLApi* api);

// Is the control's first (side 0) or second (side 1) key down?
bool held(Control control, int side);
// The key as the game names it, "-" when unbound.
std::string key_text(Control control, int side);

}  // namespace stakes::controls

// The key panel above the grade stick card, drawn with the game's own Dear ImGui (1.92.9).
#pragma once
#include "slopes.hpp"
#include <cstdint>

namespace stakes {

struct PanelRow {
    std::string keys[2];  // the second may be empty
    std::string label, value;
};

// Draws the rows with their bottom edge a little above y. Returns the panel's top edge, or y if
// nothing could be drawn.
float draw_panel(uint8_t* game, const std::vector<PanelRow>& rows, float y);

}  // namespace stakes

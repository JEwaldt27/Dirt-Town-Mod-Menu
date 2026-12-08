#pragma once
#include <vector>

// A mini-map in a corner of the screen: the terrain round the player (sampled from the
// game's ground height), the player, machines, saved spots and the edge of the map.

struct TeleportStatus;

void MinimapInit(); // load the settings file

// Game thread, every tick: refresh a slice of the terrain grid.
void MinimapTick(void* state, float (*ground_height)(void* state, float x, float z), const float bounds[4]);

// Render thread, every frame (the menu need not be open).
void MinimapDraw(bool menu_open);

// The terrain grid, for the live map page. False if nothing has been sampled yet.
struct MinimapTerrain {
    float bounds[4];      // x0, z0, x1, z1 of the grid
    float step;           // m per cell
    int cols, rows;       // cell (i, j) is heights[j * cols + i], centred at bounds + (i+0.5, j+0.5) * step
    float lo, hi;         // height range for colouring
    unsigned version;     // bumps after every full pass
    std::vector<float> heights; // NaN where not sampled yet
};
bool MinimapGetTerrain(MinimapTerrain& out);

// Keep sampling terrain even with the mini-map off (the live map is open).
void MinimapKeepSampling(bool on);

// The Map tab's controls.
void MinimapSettingsUI();

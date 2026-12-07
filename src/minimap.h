#pragma once

// A mini-map in a corner of the screen: the terrain round the player (sampled from the
// game's ground height), the player, machines, saved spots and the edge of the map.

struct TeleportStatus;

void MinimapInit(); // load the settings file

// Game thread, every tick: refresh a slice of the terrain grid.
void MinimapTick(void* state, float (*ground_height)(void* state, float x, float z), const float bounds[4]);

// Render thread, every frame (the menu need not be open).
void MinimapDraw(bool menu_open);

// The Map tab's controls.
void MinimapSettingsUI();

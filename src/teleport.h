#pragma once
#include <string>

// Player (on foot) teleport, done the way the game itself re-stands the walker:
// look up the ground height at the target x/z, then place the walker there.

bool TeleportInit();            // find the game functions; false = feature disabled
void TeleportSetHooked();       // called once the tick hook is live
void TeleportOnTick(void* state); // game thread, start of every tick

struct TeleportStatus {
    bool available;   // functions found and tick hooked
    bool in_site;     // a tick ran recently
    bool on_foot;     // the local player is a walker, not seated
    double x, y, z;   // walker body position
    float map_x0, map_z0, map_x1, map_z1; // playable rectangle
    std::string last; // result of the last teleport
};
TeleportStatus TeleportGetStatus();

void TeleportTo(double x, double z); // queued; applied on the next tick

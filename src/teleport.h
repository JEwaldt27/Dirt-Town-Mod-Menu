#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Player (on foot) teleport, done the way the game itself re-stands the walker:
// look up the ground height at the target x/z, then place the walker there.

bool TeleportInit();            // find the game functions; false = feature disabled
void TeleportSetHooked();       // called once the tick hook is live
void TeleportOnTick(void* state); // game thread, start of every tick

struct TeleportMachine {
    uintptr_t id;     // the vehicle object (stable while it exists)
    std::string name; // the game's name for it
    double x, z;
    bool station;     // forward station, crusher... (the game finds a clear spot beside these)
};

struct TeleportStatus {
    bool available;   // functions found and tick hooked
    bool in_site;     // a tick ran recently
    bool on_foot;     // the local player is a walker, not seated
    double x, y, z;   // walker body position
    float map_x0, map_z0, map_x1, map_z1; // playable rectangle
    std::string last; // result of the last teleport
    bool machines_available;               // teleport-to-machine found
    std::vector<TeleportMachine> machines; // refreshed a few times a second
    float machine_distance;                // m from a drivable vehicle
    // The local player for the mini-map: whatever they control (walker or vehicle).
    bool you_valid;
    double you_x, you_z;
    uintptr_t you_id;    // the controlled machine (skip its own marker)
    float heading;       // radians, atan2(dz, dx) of recent movement
    bool heading_valid;
};
TeleportStatus TeleportGetStatus();

void TeleportTo(double x, double z);
// The game's ground height function, or null (for other features' ground sampling).
using GroundHeightFn = float (*)(void* state, float x, float z);
GroundHeightFn TeleportGroundHeight(); // queued; applied on the next tick
// Teleport beside a machine from TeleportStatus::machines (queued likewise).
void TeleportToMachine(uintptr_t id, const std::string& name);
// How far from a drivable vehicle to land (stations use the game's clear-spot search).
void TeleportSetMachineDistance(float metres);
// Game thread only: the vehicle the local player is driving (null on foot or if unknown), with its
// name, and the state offset of the machines list it is in.
void* TeleportDrivenVehicle(void* state, std::string* name);
unsigned TeleportMachinesOffset();

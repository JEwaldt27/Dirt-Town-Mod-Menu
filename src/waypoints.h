#pragma once
#include <string>
#include <vector>

// A route of waypoints per map and save, drawn in the world as a hologram that follows
// the ground between them, and on the mini-map.

struct Waypoint {
    double x, z;
};

struct WaypointsView {
    bool known;                    // a site has loaded
    std::vector<Waypoint> points;  // in route order
    bool loop;                     // the route closes back to the first waypoint
    double length;                 // m along the ground... flat, x/z
};

void WaypointsInit(); // settings + file

// Game thread, every tick: keep the ground-following path up to date.
void WaypointsTick(void* state, float (*ground_height)(void* state, float x, float z));

// Render thread: the hologram (needs the camera) and a short message after F6.
void WaypointsDraw();

WaypointsView WaypointsGet();
void WaypointsAdd(double x, double z);  // at the end of the route
void WaypointsAddHere();                // where the player is (F6)
void WaypointsRemoveLast();             // Shift+F6
void WaypointsRemove(size_t index);
void WaypointsMove(size_t index, int delta); // reorder
void WaypointsClear();

void WaypointsTab(); // the menu tab

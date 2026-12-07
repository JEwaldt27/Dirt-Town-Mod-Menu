#pragma once
#include <string>
#include <vector>

// Saved teleport spots, kept per site (map) and per game save, in mod-menu-spots.txt.
//
// The game tells us what is loaded through its own log lines, which we read by hooking
// the formatter its logger uses:
//   site '<name>' loaded in ...          -> the current site
//   save: loaded at tick ..., from <p>   -> the current save file
//   save: wrote <p> at tick ...          -> a save file was written (first save of a fresh game)
// Until a save is known, spots belong to "<site> | unsaved" and move to the save once
// the game writes one.

bool SpotsInit(); // load the file and hook the formatter

struct Spot {
    std::string name;
    double x, z;
};

struct SpotsView {
    bool known;            // a site has loaded since the game started
    std::string site;      // e.g. "crossroads"
    std::string save;      // save file name, or "" if not saved yet
    std::vector<Spot> spots;
};
SpotsView SpotsGet();

void SpotsAdd(const std::string& name, double x, double z);
void SpotsRemove(size_t index);
void SpotsRename(size_t index, const std::string& name);

// The key for the map and save being played ("<site> | <save or 'unsaved'>"), or false
// if no site has loaded yet. Other per-map features (waypoints) file their data under it.
bool SpotsCurrentKey(std::string& key);

// Called (under the spots lock: keep it short, don't call back in) when a fresh run's
// first save moves "<site> | unsaved" to "<site> | <save>", so others can follow.
void SpotsOnKeyMoved(void (*fn)(const std::string& from, const std::string& to));

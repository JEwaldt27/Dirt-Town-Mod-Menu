#pragma once

// The live map: a full-window map of the site in a web browser (for a second monitor).
//
// A tiny HTTP server inside the mod, on 127.0.0.1 only, serves the page (src/livemap.html,
// built into the DLL) and the data it polls: /state (you, machines, spots, waypoints) and
// /terrain (the mini-map's height grid). The page can also ask for a teleport or a waypoint.
// The same page is written to "Mod Menu Files\live-map.html" to open as a local file.

void LiveMapInit();       // settings, the page file, and the server if it was left on
void LiveMapSettingsUI(); // its section of the Map tab

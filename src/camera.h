#pragma once

// The game's camera, for drawing things in the 3D world from the overlay.
//
// Two cameras, both fed to the game's world-to-screen function by the game itself:
//  - play: the play loop keeps its client object on its own stack for as long as you
//    play; we catch it as the loop constructs it, and its camera is client+0x34A80.
//  - level editor: its frame function gets its own client object (camera +0x1AE80).
// We call the same world-to-screen function with whichever camera is live.

bool CameraInit();   // find + hook; false = 3D drawing disabled
bool CameraReady();  // the HUD drew a frame recently (we're in a site, not loading)

// World position (metres) to screen pixels for a screen of w x h. False if the point
// is behind the camera.
bool CameraProject(double x, double y, double z, float w, float h, float& sx, float& sy);

// Where the camera is.
bool CameraPosition(double& x, double& y, double& z);

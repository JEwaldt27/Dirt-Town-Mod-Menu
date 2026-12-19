#pragma once

// The roller packs the ground under its drum to 100% in one pass.
bool CompactInit();               // finds the roller panel's ground reading and the ground's cell lookup
void CompactOnTick(void* state);  // game thread: packs the ground under the drum while switched on
void CompactUI();                 // the "Roller" section of the World tab

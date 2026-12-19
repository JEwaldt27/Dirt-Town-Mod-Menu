#pragma once

// Fill the bed of the truck you are driving (the dump truck's body) with a material, through the
// game's own routine that puts a truck's load back when a save loads.
bool TruckLoadInit();               // finds the routine and the site's materials list
void TruckLoadOnTick(void* state);  // game thread: does a queued fill, keeps the materials list
void TruckLoadUI();                 // the "Truck bed" section of the World tab

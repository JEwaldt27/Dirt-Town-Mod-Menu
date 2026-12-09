#pragma once

// The forward station's shop: sell the game's own machines (dozer, excavator, hauler ...) on its
// board, at prices set in the menu, and an "everything is free" switch.
bool ShopInit();               // finds the game's shop list and the routines that build it
void ShopOnTick(void* state);  // applies menu changes on the game's own thread
void ShopUI();                 // the Shop section of the Money tab

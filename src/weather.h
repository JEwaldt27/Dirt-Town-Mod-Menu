#pragma once

// Weather and time of day: the season (the game's own routine), held weather figures and the hour.
bool WeatherInit();
void WeatherOnTick(void* state);   // the game's thread: season changes and held figures
void WeatherUI();                  // the World tab

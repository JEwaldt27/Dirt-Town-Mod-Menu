#pragma once
#include <string>

// The mod runs either as version.dll next to dirttown.exe (on its own), or as a code mod of the
// Dirt Town Mod Loader (mods\mod_menu\DirtTownModMenu.dll), which is then the version.dll.
// Our hooks don't touch the code the loader changes, so both ways run the same code; this only
// tells them apart, for the log, the menu and the default keys.

void LoaderModeInit(void* self_module); // from DllMain
bool LoaderMode();                      // loaded by the Mod Loader (not as version.dll)
std::string LoaderVersion();            // the loader's version ("2.3.0"), "" if unknown

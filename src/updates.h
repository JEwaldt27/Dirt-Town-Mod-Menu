#pragma once

// Update check, once per game start, on a background thread (turn off in the menu: [updates] check):
//  - this menu: the latest release of github.com/JEwaldt27/Dirt-Town-Mod-Menu;
//  - the Dirt Town Mod Loader, only when it loaded us: the version in its source on GitHub
//    (src/loader.cpp, LOADER_VERSION), else its latest release.
// A newer version shows a notice at the top of the screen for a while, and a line in the menu
// with a button to the download page. Only a generic program name is sent, nothing about the user.

void UpdatesInit();   // read the setting, start the check
void UpdatesNotice(); // every frame: the notice at the top of the screen
void UpdatesUI();     // in the menu: update lines and the Updates section

#pragma once

// The mod's keys, changeable in the menu and kept in mod-menu-settings.ini [keys].
enum KeyAction {
    KEY_MENU,      // open / close the menu
    KEY_MENU_ALT,  // a second key for it (for keyboards without Insert)
    KEY_WAYPOINT,  // place a waypoint; with Shift, remove the last one
    KEY_COUNT
};

void KeysInit();              // after LoaderModeInit: the waypoint key's default depends on it
bool KeyIs(KeyAction a, unsigned vk);
const char* KeyLabel(KeyAction a); // "F6", "Insert", "none"

// From the window procedure, before anything else: true when the key was taken to change a binding.
bool KeysCapture(unsigned msg, unsigned long long wp);

void KeysUI(); // the Keys section of the menu

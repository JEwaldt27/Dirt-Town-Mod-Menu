#pragma once
#include <cstdarg>

// Appends a line to "Mod Menu Files\mod-menu.log" in the game folder.
void Log(const char* fmt, ...);
void LogInit(void* module); // files go next to dirttown.exe, wherever this DLL is

#include <string>
// Full path of a file in "<game folder>\Mod Menu Files\".
std::wstring ModFilePath(const wchar_t* name);

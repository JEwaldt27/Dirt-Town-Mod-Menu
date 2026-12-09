#include "log.h"
#include <windows.h>
#include <cstdio>
#include <mutex>

static std::mutex g_log_mutex;
static wchar_t g_log_path[MAX_PATH];
static wchar_t g_dir[MAX_PATH];

// All the mod's files live in "<game folder>\Mod Menu Files\".
void LogInit(void* module)
{
    wchar_t game_dir[MAX_PATH];
    (void)module; // under the Mod Loader we live in mods\mod_menu: keep the files by the game anyway
    GetModuleFileNameW(nullptr, game_dir, MAX_PATH);
    wchar_t* slash = wcsrchr(game_dir, L'\\');
    if (slash) *(slash + 1) = 0;

    std::wstring dir = std::wstring(game_dir) + L"Mod Menu Files\\";
    CreateDirectoryW(dir.c_str(), nullptr); // fine if it already exists
    if (GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES) dir = game_dir; // fall back to the game folder
    wcsncpy(g_dir, dir.c_str(), MAX_PATH - 1);

    // Files from earlier versions of the mod sat in the game folder: move them in.
    if (dir != game_dir) {
        std::wstring old_spots = std::wstring(game_dir) + L"mod-menu-spots.txt";
        MoveFileExW(old_spots.c_str(), (dir + L"mod-menu-spots.txt").c_str(), 0); // never overwrites
        DeleteFileW((std::wstring(game_dir) + L"mod-menu.log").c_str());
    }

    // Fresh log each launch; the last one is kept, so a crash's log survives the restart.
    wcsncpy(g_log_path, (dir + L"mod-menu.log").c_str(), MAX_PATH - 1);
    MoveFileExW(g_log_path, (dir + L"mod-menu.prev.log").c_str(), MOVEFILE_REPLACE_EXISTING);
    FILE* f = _wfopen(g_log_path, L"w");
    if (f) fclose(f);
}

void Log(const char* fmt, ...)
{
    std::lock_guard<std::mutex> lock(g_log_mutex);
    FILE* f = _wfopen(g_log_path, L"a");
    if (!f) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

std::wstring ModFilePath(const wchar_t* name) { return std::wstring(g_dir) + name; }

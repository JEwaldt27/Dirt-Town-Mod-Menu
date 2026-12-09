#include <windows.h>
#include <MinHook.h>
#include "game.h"
#include "shop.h"
#include "weather.h"
#include "blast.h"
#include "log.h"
#include "overlay.h"
#include "spots.h"
#include "minimap.h"
#include "waypoints.h"
#include "camera.h"
#include "livemap.h"
#include "keys.h"
#include "loadermode.h"
#include "mod_version.h"
#include "updates.h"

bool LoadRealVersionDll();

static DWORD WINAPI InitThread(LPVOID)
{
    if (LoaderMode())
        Log("Dirt Town mod menu v%s loaded by the Mod Loader %s", MOD_VERSION,
            LoaderVersion().empty() ? "(version unknown)" : LoaderVersion().c_str());
    else
        Log("Dirt Town mod menu v%s loaded", MOD_VERSION);
    KeysInit();
    UpdatesInit(); // background thread: never holds up the game
    if (MH_Initialize() != MH_OK) {
        Log("MinHook failed to initialise");
        return 0;
    }
    MinimapInit();
    WaypointsInit();
    LiveMapInit();
    SpotsInit(); // first: it must see the site load, which can follow startup quickly
    GameInit();
    ShopInit();
    WeatherInit();
    BlastInit();
    if (!CameraInit()) Log("camera: not found -- the waypoint hologram is off (the route still shows on the mini-map)");
    OverlayInit();
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        LoaderModeInit(inst);
        LogInit(inst);
        if (!LoadRealVersionDll()) return FALSE;
        // Only mod the game itself, not any other program that might load this file.
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        const wchar_t* name = wcsrchr(exe, L'\\');
        name = name ? name + 1 : exe;
        if (lstrcmpiW(name, L"dirttown.exe") == 0)
            CloseHandle(CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr));
    }
    return TRUE;
}

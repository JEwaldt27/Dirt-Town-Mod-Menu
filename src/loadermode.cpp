#include "loadermode.h"
#include <windows.h>

namespace {
bool g_loader = false;
std::string g_version;

// The start of the loader's API table (sdk/modloader.h, MLApi): every version begins like this.
struct LoaderApiHead {
    int version;
    const char* loader_version;
};
using GetApiFn = const LoaderApiHead* (*)(int version);
} // namespace

void LoaderModeInit(void* self)
{
    wchar_t path[MAX_PATH];
    GetModuleFileNameW((HMODULE)self, path, MAX_PATH);
    const wchar_t* name = wcsrchr(path, L'\\');
    name = name ? name + 1 : path;
    g_loader = lstrcmpiW(name, L"version.dll") != 0;
    if (!g_loader) return;

    // The loader is the version.dll in the game folder; it exports ModLoaderApi.
    wchar_t dll[MAX_PATH];
    GetModuleFileNameW(nullptr, dll, MAX_PATH);
    wchar_t* slash = wcsrchr(dll, L'\\');
    if (!slash) return;
    lstrcpyW(slash + 1, L"version.dll");
    HMODULE h = GetModuleHandleW(dll);
    auto get = h ? (GetApiFn)(void*)GetProcAddress(h, "ModLoaderApi") : nullptr;
    const LoaderApiHead* api = get ? get(1) : nullptr;
    if (api && api->loader_version) g_version = api->loader_version;
}

bool LoaderMode() { return g_loader; }
std::string LoaderVersion() { return g_version; }

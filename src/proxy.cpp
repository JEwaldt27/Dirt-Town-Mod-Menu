// version.dll proxy: the game imports VERSION.dll, so Windows loads this file from
// the game folder first. Every export jumps straight to the real System32 version.dll,
// so the game sees no difference.
#include <windows.h>
#include "log.h"

#define PROXY_EXPORTS(X)                \
    X(GetFileVersionInfoA, 0)           \
    X(GetFileVersionInfoByHandle, 1)    \
    X(GetFileVersionInfoExA, 2)         \
    X(GetFileVersionInfoExW, 3)         \
    X(GetFileVersionInfoSizeA, 4)       \
    X(GetFileVersionInfoSizeExA, 5)     \
    X(GetFileVersionInfoSizeExW, 6)     \
    X(GetFileVersionInfoSizeW, 7)       \
    X(GetFileVersionInfoW, 8)           \
    X(VerFindFileA, 9)                  \
    X(VerFindFileW, 10)                 \
    X(VerInstallFileA, 11)              \
    X(VerInstallFileW, 12)              \
    X(VerLanguageNameA, 13)             \
    X(VerLanguageNameW, 14)             \
    X(VerQueryValueA, 15)               \
    X(VerQueryValueW, 16)

extern "C" { void* g_real_version[17] = {}; }

// One tail-jump stub per export: jmp through the table, arguments untouched.
#define STR2(x) #x
#define STR(x) STR2(x)
#define MAKE_STUB(name, idx)                                         \
    asm(".globl Proxy_" #name "\n"                                    \
        "Proxy_" #name ":\n"                                          \
        "    jmp *g_real_version+" STR(idx) "*8(%rip)\n");
PROXY_EXPORTS(MAKE_STUB)

bool LoadRealVersionDll()
{
    wchar_t path[MAX_PATH];
    UINT n = GetSystemDirectoryW(path, MAX_PATH);
    if (n == 0 || n > MAX_PATH - 20) return false;
    lstrcatW(path, L"\\version.dll");
    HMODULE real = LoadLibraryW(path);
    if (!real) return false;
#define RESOLVE(name, idx) g_real_version[idx] = (void*)GetProcAddress(real, #name);
    PROXY_EXPORTS(RESOLVE)
    return true;
}

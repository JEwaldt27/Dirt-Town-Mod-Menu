// Dirt Town Mod Menu installer: copies the version.dll next to this exe into the game folder.
//
// Finds the game through Steam (the registry, then every library in libraryfolders.vdf), and
// lets the user pick any folder instead. Install, update and uninstall.
// It installs as version.dll next to dirttown.exe. Versions up to 1.5.0 could also be installed as a
// Dirt Town Mod Loader mod (mods\mod_menu): that copy is removed on install and uninstall. If the Mod
// Loader's version.dll is there, it is replaced (kept as version.dll.bak), like any other version.dll.
// If the folder needs admin rights it re-runs itself elevated for just the copy:
// "/install <folder>" or "/uninstall <folder>", exit code 0 on success.
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <string>
#include <vector>

namespace {

const wchar_t kTitle[] = L"Dirt Town Mod Menu - Installer";
const wchar_t kGameExe[] = L"dirttown.exe";
const wchar_t kDll[] = L"version.dll";
const char kMarker[] = "Dirt Town Mod Menu"; // text inside the mod's DLL
const char kLoaderMarker[] = "ModLoaderApi";  // the Mod Loader's export (checked after ours)
const wchar_t kModDir[] = L"mods\\mod_menu";   // where 1.5.0 went under the Mod Loader
const wchar_t kModDll[] = L"DirtTownModMenu.dll";

enum { ID_PATH = 100, ID_BROWSE, ID_FIND, ID_INSTALL, ID_UNINSTALL, ID_CLOSE, ID_STATUS, ID_SOURCE };

HWND g_wnd, g_path, g_status, g_source, g_install, g_uninstall;
HFONT g_font, g_bold;
std::wstring g_src_dll; // the version.dll next to this exe
bool g_src_ok = false;

// ---- files ------------------------------------------------------------------------------

std::wstring ExeDir()
{
    wchar_t b[MAX_PATH];
    GetModuleFileNameW(nullptr, b, MAX_PATH);
    std::wstring s = b;
    return s.substr(0, s.find_last_of(L"\\/") + 1);
}

std::wstring Join(std::wstring dir, const std::wstring& name)
{
    if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/') dir += L'\\';
    return dir + name;
}

bool FileExists(const std::wstring& p)
{
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirExists(const std::wstring& p)
{
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool ReadFileBytes(const std::wstring& p, std::string& out)
{
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size;
    bool ok = GetFileSizeEx(h, &size) && size.QuadPart < (64 << 20);
    if (ok) {
        out.resize((size_t)size.QuadPart);
        DWORD got = 0;
        ok = ReadFile(h, out.data(), (DWORD)out.size(), &got, nullptr) && got == out.size();
    }
    CloseHandle(h);
    return ok;
}

// Is this version.dll ours (rather than another mod's or a tool's)?
bool IsOurDll(const std::wstring& p)
{
    std::string bytes;
    return ReadFileBytes(p, bytes) && bytes.find(kMarker) != std::string::npos;
}

bool IsLoaderDll(const std::wstring& p)
{
    std::string bytes;
    return ReadFileBytes(p, bytes) && bytes.find(kMarker) == std::string::npos &&
           bytes.find(kLoaderMarker) != std::string::npos;
}

// What is installed in a game folder.
struct FolderState {
    bool loader = false;      // the Mod Loader is the version.dll
    bool standalone = false;  // our version.dll
    bool as_mod = false;      // our DLL in mods\mod_menu
    bool other_dll = false;   // some other version.dll
};

FolderState Inspect(const std::wstring& folder)
{
    FolderState st;
    std::wstring dll = Join(folder, kDll);
    if (FileExists(dll)) {
        if (IsOurDll(dll)) st.standalone = true;
        else if (IsLoaderDll(dll)) st.loader = true;
        else st.other_dll = true;
    }
    std::wstring mod = Join(Join(folder, kModDir), kModDll);
    st.as_mod = FileExists(mod) && IsOurDll(mod);
    return st;
}

bool GameRunning()
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{ sizeof pe };
    bool found = false;
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
        if (_wcsicmp(pe.szExeFile, kGameExe) == 0) { found = true; break; }
    CloseHandle(snap);
    return found;
}

// ---- finding the game -------------------------------------------------------------------

std::wstring RegString(HKEY root, const wchar_t* key, const wchar_t* value, REGSAM view = 0)
{
    wchar_t buf[MAX_PATH * 2];
    DWORD size = sizeof buf;
    if (RegGetValueW(root, key, value, RRF_RT_REG_SZ | (view == KEY_WOW64_32KEY ? RRF_SUBKEY_WOW6432KEY : 0), nullptr,
                     buf, &size) != ERROR_SUCCESS)
        return {};
    std::wstring s = buf;
    for (auto& c : s) if (c == L'/') c = L'\\';
    return s;
}

std::wstring Utf8ToWide(const std::string& s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

// Steam library folders: Steam's own folder plus every "path" in libraryfolders.vdf.
std::vector<std::wstring> SteamLibraries()
{
    std::vector<std::wstring> libs;
    auto Add = [&](std::wstring p) {
        while (!p.empty() && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
        if (p.empty() || !DirExists(p)) return;
        for (auto& l : libs) if (_wcsicmp(l.c_str(), p.c_str()) == 0) return;
        libs.push_back(p);
    };
    std::vector<std::wstring> steam = {
        RegString(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath"),
        RegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath", KEY_WOW64_32KEY),
        RegString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath"),
        L"C:\\Program Files (x86)\\Steam",
        L"C:\\Program Files\\Steam",
    };
    for (auto& s : steam) {
        if (s.empty()) continue;
        Add(s);
        std::string vdf;
        if (!ReadFileBytes(Join(s, L"steamapps\\libraryfolders.vdf"), vdf)) continue;
        // lines like:  "path"		"D:\\SteamLibrary"
        size_t p = 0;
        while ((p = vdf.find("\"path\"", p)) != std::string::npos) {
            p += 6;
            size_t a = vdf.find('"', p), b = a == std::string::npos ? a : vdf.find('"', a + 1);
            while (b != std::string::npos && vdf[b - 1] == '\\' && vdf[b - 2] != '\\') b = vdf.find('"', b + 1);
            if (a == std::string::npos || b == std::string::npos) break;
            std::string v = vdf.substr(a + 1, b - a - 1), u;
            for (size_t i = 0; i < v.size(); ++i) {
                if (v[i] == '\\' && i + 1 < v.size()) ++i;
                u += v[i];
            }
            Add(Utf8ToWide(u));
            p = b + 1;
        }
    }
    // Common places for a library on another drive.
    for (wchar_t d = L'C'; d <= L'Z'; ++d) {
        std::wstring root = std::wstring(1, d) + L":\\";
        if (GetDriveTypeW(root.c_str()) != DRIVE_FIXED) continue;
        Add(root + L"SteamLibrary");
        Add(root + L"Steam");
        Add(root + L"Games\\Steam");
        Add(root + L"Games\\SteamLibrary");
    }
    return libs;
}

std::wstring FindGame()
{
    for (auto& lib : SteamLibraries()) {
        std::wstring common = Join(lib, L"steamapps\\common");
        std::wstring direct = Join(common, L"Dirt Town");
        if (FileExists(Join(direct, kGameExe))) return direct;
        // Renamed folder: look one level down for the exe.
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(Join(common, L"*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        std::wstring hit;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
            std::wstring dir = Join(common, fd.cFileName);
            if (FileExists(Join(dir, kGameExe))) { hit = dir; break; }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        if (!hit.empty()) return hit;
    }
    // Run from inside the game folder?
    std::wstring here = ExeDir();
    if (FileExists(Join(here, kGameExe))) return here.substr(0, here.size() - 1);
    return {};
}

// ---- install / uninstall ----------------------------------------------------------------

// 0 = done, otherwise a Win32 error code.
DWORD CopyOver(const std::wstring& src, const std::wstring& dst)
{
    std::wstring tmp = dst + L".new";
    if (!CopyFileW(src.c_str(), tmp.c_str(), FALSE)) return GetLastError();
    if (!MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DWORD e = GetLastError();
        DeleteFileW(tmp.c_str());
        return e;
    }
    return 0;
}

// The old loader-mod copy (1.5.0), if there is one.
DWORD RemoveOldModCopy(const std::wstring& folder)
{
    if (!Inspect(folder).as_mod) return 0;
    std::wstring dir = Join(folder, kModDir);
    if (!DeleteFileW(Join(dir, kModDll).c_str())) return GetLastError();
    DeleteFileW(Join(dir, L"mod.toml").c_str());
    RemoveDirectoryW(dir.c_str()); // only if nothing else is in it
    return 0;
}

DWORD DoInstall(const std::wstring& src, const std::wstring& folder)
{
    if (DWORD e = CopyOver(src, Join(folder, kDll))) return e;
    return RemoveOldModCopy(folder);
}

// Removes ours wherever it is: our version.dll, and the old loader mod folder.
DWORD DoUninstall(const std::wstring& folder)
{
    FolderState st = Inspect(folder);
    if (st.standalone && !DeleteFileW(Join(folder, kDll).c_str())) return GetLastError();
    return RemoveOldModCopy(folder);
}

bool NeedsAdmin(DWORD e) { return e == ERROR_ACCESS_DENIED || e == ERROR_PRIVILEGE_NOT_HELD; }

// Re-run this exe as admin for one action. Returns its exit code, or the launch error.
DWORD RunElevated(const wchar_t* verb, const std::wstring& folder)
{
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring args = std::wstring(verb) + L" \"" + folder + L"\"";
    SHELLEXECUTEINFOW sei{ sizeof sei };
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.hwnd = g_wnd;
    sei.lpVerb = L"runas";
    sei.lpFile = exe;
    sei.lpParameters = args.c_str();
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei)) return GetLastError();
    WaitForSingleObject(sei.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
    return code;
}

std::wstring ErrorText(DWORD e)
{
    if (e == ERROR_CANCELLED) return L"You cancelled the administrator prompt.";
    if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION)
        return L"The file is in use. Close Dirt Town and try again.";
    wchar_t* msg = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                   e, 0, (wchar_t*)&msg, 0, nullptr);
    std::wstring s = msg ? msg : L"Unknown error.";
    if (msg) LocalFree(msg);
    while (!s.empty() && (s.back() == L'\n' || s.back() == L'\r')) s.pop_back();
    return s + L" (error " + std::to_wstring(e) + L")";
}

// ---- the window -------------------------------------------------------------------------

std::wstring PathText()
{
    int n = GetWindowTextLengthW(g_path);
    std::wstring s(n, 0);
    GetWindowTextW(g_path, s.data(), n + 1);
    // trim spaces and quotes (pasted paths often have them)
    while (!s.empty() && (s.back() == L' ' || s.back() == L'"' || s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    while (!s.empty() && (s[0] == L' ' || s[0] == L'"')) s.erase(0, 1);
    return s;
}

std::wstring g_status_text;
COLORREF g_status_colour = RGB(0, 0, 0);

void SetStatus(const std::wstring& text, COLORREF colour)
{
    g_status_text = text;
    g_status_colour = colour;
    SetWindowTextW(g_status, text.c_str());
    InvalidateRect(g_status, nullptr, TRUE);
}

const COLORREF kGood = RGB(0, 128, 40), kWarn = RGB(176, 96, 0), kBad = RGB(192, 0, 0);

void Refresh()
{
    std::wstring folder = PathText();
    bool has_game = !folder.empty() && FileExists(Join(folder, kGameExe));
    FolderState st = folder.empty() ? FolderState{} : Inspect(folder);
    bool ours = st.standalone;

    if (folder.empty()) SetStatus(L"Choose the Dirt Town game folder (the one with dirttown.exe in it).", kWarn);
    else if (!DirExists(folder)) SetStatus(L"That folder doesn't exist.", kBad);
    else if (!has_game) SetStatus(L"dirttown.exe isn't in this folder. Is it the right one?", kWarn);
    else if (st.loader)
        SetStatus(L"Dirt Town found, with the Mod Loader's version.dll. Install replaces it with the menu "
                  L"(the loader is kept as version.dll.bak).", kWarn);
    else if (st.as_mod && !ours)
        SetStatus(L"Dirt Town found, with an older copy of the menu in mods\\mod_menu. Install moves it to "
                  L"version.dll.", kGood);
    else if (ours) SetStatus(L"Dirt Town found. The mod is installed here: Install will update it.", kGood);
    else if (st.other_dll) SetStatus(L"Dirt Town found. A different version.dll is already here (another mod?).", kWarn);
    else SetStatus(L"Dirt Town found. Ready to install.", kGood);

    SetWindowTextW(g_install, ours ? L"&Update" : L"&Install");
    EnableWindow(g_install, g_src_ok && !folder.empty() && DirExists(folder));
    EnableWindow(g_uninstall, st.standalone || st.as_mod);
}

void Browse()
{
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dlg->SetTitle(L"Choose the Dirt Town game folder (where dirttown.exe is)");
    std::wstring cur = PathText();
    IShellItem* start = nullptr;
    if (!cur.empty() && DirExists(cur) && SUCCEEDED(SHCreateItemFromParsingName(cur.c_str(), nullptr, IID_PPV_ARGS(&start)))) {
        dlg->SetFolder(start);
        start->Release();
    }
    if (SUCCEEDED(dlg->Show(g_wnd))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            wchar_t* path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                SetWindowTextW(g_path, path);
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dlg->Release();
    Refresh();
}

void AutoFind(bool quiet)
{
    SetCursor(LoadCursor(nullptr, IDC_WAIT));
    std::wstring found = FindGame();
    if (!found.empty()) SetWindowTextW(g_path, found.c_str());
    Refresh();
    if (found.empty()) {
        SetStatus(L"Couldn't find Dirt Town automatically. Click Browse and choose its folder.", kWarn);
        if (!quiet)
            MessageBoxW(g_wnd,
                        L"Dirt Town wasn't found in your Steam libraries.\n\n"
                        L"Click Browse and choose the game folder. To find it: in Steam, right-click Dirt Town, "
                        L"then Manage > Browse local files.",
                        kTitle, MB_ICONINFORMATION);
    }
}

void Install()
{
    std::wstring folder = PathText();
    if (!FileExists(Join(folder, kGameExe)) &&
        MessageBoxW(g_wnd, L"dirttown.exe isn't in this folder, so it may not be the game folder.\n\nInstall here anyway?",
                    kTitle, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    std::wstring dll = Join(folder, kDll);
    FolderState st = Inspect(folder);
    if (st.loader &&
        MessageBoxW(g_wnd,
                    L"The Dirt Town Mod Loader is installed here (its version.dll). The menu no longer runs under "
                    L"it: installing replaces the loader with the menu.\n\nReplace it? (It will be kept as "
                    L"version.dll.bak.)",
                    kTitle, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    if (st.other_dll &&
        MessageBoxW(g_wnd,
                    L"There is already a version.dll in this folder, and it isn't this mod. It may belong to another "
                    L"mod or tool.\n\nReplace it? (It will be kept as version.dll.bak.)",
                    kTitle, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;
    if (GameRunning()) {
        MessageBoxW(g_wnd, L"Dirt Town is running. Close the game first, then click Install again.", kTitle,
                    MB_ICONWARNING);
        return;
    }
    if (st.other_dll || st.loader) CopyFileW(dll.c_str(), (dll + L".bak").c_str(), FALSE);

    DWORD e = DoInstall(g_src_dll, folder);
    if (NeedsAdmin(e) &&
        MessageBoxW(g_wnd, L"Windows needs administrator permission to write to this folder.\n\nContinue?", kTitle,
                    MB_OKCANCEL | MB_ICONINFORMATION) == IDOK)
        e = RunElevated(L"/install", folder);
    Refresh();
    if (e == 0)
        MessageBoxW(g_wnd,
                    L"The mod is installed.\n\nStart Dirt Town and press Insert (or F7) to open the menu.\n"
                    L"Its files and logs go in a \"Mod Menu Files\" folder next to the game.",
                    kTitle, MB_ICONINFORMATION);
    else
        MessageBoxW(g_wnd, (L"Couldn't install the mod.\n\n" + ErrorText(e)).c_str(), kTitle, MB_ICONERROR);
}

void Uninstall()
{
    std::wstring folder = PathText();
    if (MessageBoxW(g_wnd,
                    L"Remove the mod from this folder?\n\n"
                    L"Your saved spots, waypoints and settings in \"Mod Menu Files\" are kept; delete that folder "
                    L"yourself if you don't want them.",
                    kTitle, MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    if (GameRunning()) {
        MessageBoxW(g_wnd, L"Dirt Town is running. Close the game first.", kTitle, MB_ICONWARNING);
        return;
    }
    bool had_standalone = Inspect(folder).standalone;
    DWORD e = DoUninstall(folder);
    if (NeedsAdmin(e)) e = RunElevated(L"/uninstall", folder);
    // Put back a version.dll we set aside when installing over someone else's.
    std::wstring dll = Join(folder, kDll);
    if (e == 0 && had_standalone && FileExists(dll + L".bak")) MoveFileExW((dll + L".bak").c_str(), dll.c_str(), 0);
    Refresh();
    if (e == 0) MessageBoxW(g_wnd, L"The mod has been removed.", kTitle, MB_ICONINFORMATION);
    else MessageBoxW(g_wnd, (L"Couldn't remove the mod.\n\n" + ErrorText(e)).c_str(), kTitle, MB_ICONERROR);
}

int g_dpi = 96;
int S(int v) { return MulDiv(v, g_dpi, 96); }

HWND Make(const wchar_t* cls, const wchar_t* text, DWORD style, int id, HWND parent, DWORD ex = 0)
{
    HWND h = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, parent,
                             (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_font, TRUE);
    return h;
}

void MakeFonts()
{
    if (g_font) DeleteObject(g_font);
    if (g_bold) DeleteObject(g_bold);
    NONCLIENTMETRICSW ncm{ sizeof ncm };
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0, g_dpi);
    g_font = CreateFontIndirectW(&ncm.lfMessageFont);
    LOGFONTW lf = ncm.lfMessageFont;
    lf.lfHeight = lf.lfHeight * 3 / 2;
    lf.lfWeight = FW_SEMIBOLD;
    g_bold = CreateFontIndirectW(&lf);
}

HWND g_heading, g_label, g_find, g_browse, g_close;

void Layout()
{
    RECT rc;
    GetClientRect(g_wnd, &rc);
    int w = rc.right, h = rc.bottom, m = S(18), bh = S(30), bw = S(100), gap = S(8);
    MoveWindow(g_heading, m, m, w - 2 * m, S(30), TRUE);
    MoveWindow(g_source, m, m + S(34), w - 2 * m, S(20), TRUE);
    int y = m + S(70);
    MoveWindow(g_label, m, y, w - 2 * m, S(20), TRUE);
    y += S(24);
    MoveWindow(g_path, m, y + S(2), w - 2 * m - 2 * (bw + gap), S(26), TRUE);
    MoveWindow(g_find, w - m - 2 * bw - gap, y, bw, bh, TRUE);
    MoveWindow(g_browse, w - m - bw, y, bw, bh, TRUE);
    y += bh + S(10);
    MoveWindow(g_status, m, y, w - 2 * m, S(40), TRUE);
    int by = h - m - bh;
    MoveWindow(g_close, w - m - bw, by, bw, bh, TRUE);
    MoveWindow(g_uninstall, m, by, bw, bh, TRUE);
    MoveWindow(g_install, w - m - 2 * bw - gap, by, bw, bh, TRUE);
}

void CreateControls(HWND wnd)
{
    g_heading = Make(L"STATIC", L"Dirt Town Mod Menu", SS_LEFT, 0, wnd);
    SendMessageW(g_heading, WM_SETFONT, (WPARAM)g_bold, TRUE);
    g_source = Make(L"STATIC", L"", SS_LEFT | SS_PATHELLIPSIS, ID_SOURCE, wnd);
    g_label = Make(L"STATIC", L"Game folder (where dirttown.exe is):", SS_LEFT, 0, wnd);
    g_path = Make(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, ID_PATH, wnd, WS_EX_CLIENTEDGE);
    g_find = Make(L"BUTTON", L"&Find it", BS_PUSHBUTTON | WS_TABSTOP, ID_FIND, wnd);
    g_browse = Make(L"BUTTON", L"&Browse...", BS_PUSHBUTTON | WS_TABSTOP, ID_BROWSE, wnd);
    g_status = Make(L"STATIC", L"", SS_LEFT, ID_STATUS, wnd);
    g_install = Make(L"BUTTON", L"&Install", BS_DEFPUSHBUTTON | WS_TABSTOP, ID_INSTALL, wnd);
    g_uninstall = Make(L"BUTTON", L"&Uninstall", BS_PUSHBUTTON | WS_TABSTOP, ID_UNINSTALL, wnd);
    g_close = Make(L"BUTTON", L"Close", BS_PUSHBUTTON | WS_TABSTOP, ID_CLOSE, wnd);
    SendMessageW(g_path, EM_SETCUEBANNER, TRUE, (LPARAM)L"e.g. C:\\Program Files (x86)\\Steam\\steamapps\\common\\Dirt Town");

    if (g_src_ok)
        SetWindowTextW(g_source, (L"Installs: " + g_src_dll).c_str());
    else
        SetWindowTextW(g_source, L"version.dll is missing: put it in the same folder as this installer.");
    SetFocus(g_install);
}

LRESULT CALLBACK WndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        g_wnd = wnd;
        CreateControls(wnd);
        Layout();
        AutoFind(true);
        return 0;
    case WM_SIZE:
        if (g_close) Layout();
        return 0;
    case WM_DPICHANGED: {
        g_dpi = HIWORD(wp);
        MakeFonts();
        EnumChildWindows(wnd, [](HWND c, LPARAM) -> BOOL { SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE); return TRUE; }, 0);
        SendMessageW(g_heading, WM_SETFONT, (WPARAM)g_bold, TRUE);
        RECT* r = (RECT*)lp;
        SetWindowPos(wnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        SetBkMode(dc, TRANSPARENT);
        if ((HWND)lp == g_status) SetTextColor(dc, g_status_colour);
        else if ((HWND)lp == g_source && !g_src_ok) SetTextColor(dc, kBad);
        else if ((HWND)lp == g_source) SetTextColor(dc, RGB(96, 96, 96));
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_PATH: if (HIWORD(wp) == EN_CHANGE) Refresh(); break;
        case ID_BROWSE: Browse(); break;
        case ID_FIND: AutoFind(false); break;
        case ID_INSTALL: Install(); break;
        case ID_UNINSTALL: Uninstall(); break;
        case ID_CLOSE: case IDCANCEL: DestroyWindow(wnd); break;
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(wnd, msg, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show)
{
    g_src_dll = ExeDir() + kDll;
    g_src_ok = FileExists(g_src_dll) && IsOurDll(g_src_dll);

    // Elevated helper: one action, no window.
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argc == 3 && _wcsicmp(argv[1], L"/install") == 0) return (int)(g_src_ok ? DoInstall(g_src_dll, argv[2]) : ERROR_FILE_NOT_FOUND);
    if (argc == 3 && _wcsicmp(argv[1], L"/uninstall") == 0) return (int)DoUninstall(argv[2]);

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc{ sizeof icc, ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc{ sizeof wc };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"DirtTownModInstaller";
    RegisterClassExW(&wc);

    POINT pt{ 0, 0 };
    g_dpi = (int)GetDpiForSystem();
    if (HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY)) {
        UINT dx, dy;
        typedef HRESULT(WINAPI * GetDpiForMonitorFn)(HMONITOR, int, UINT*, UINT*);
        if (HMODULE sh = LoadLibraryW(L"shcore.dll"))
            if (auto f = (GetDpiForMonitorFn)GetProcAddress(sh, "GetDpiForMonitor"))
                if (SUCCEEDED(f(mon, 0, &dx, &dy))) g_dpi = (int)dx;
    }
    MakeFonts();

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r{ 0, 0, S(640), S(250) };
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, g_dpi);
    int ww = r.right - r.left, wh = r.bottom - r.top;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - ww) / 2, sy = (GetSystemMetrics(SM_CYSCREEN) - wh) / 2;
    HWND wnd = CreateWindowExW(0, wc.lpszClassName, kTitle, style, sx, sy, ww, wh, nullptr, nullptr, inst, nullptr);
    ShowWindow(wnd, show);
    UpdateWindow(wnd);

    if (!g_src_ok)
        MessageBoxW(wnd,
                    FileExists(g_src_dll)
                        ? L"The version.dll next to this installer isn't the Dirt Town Mod Menu.\n\nDownload the mod again and keep both files together."
                        : L"version.dll wasn't found next to this installer.\n\nExtract both files from the download into the same folder, then run the installer again.",
                    kTitle, MB_ICONERROR);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0)) {
        if (IsDialogMessageW(wnd, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    CoUninitialize();
    return 0;
}

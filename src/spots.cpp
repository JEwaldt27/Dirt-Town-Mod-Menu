#include "spots.h"
#include "log.h"
#include "sig.h"
#include <windows.h>
#include <MinHook.h>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>

namespace {

// The game's info logger: its prologue (it keeps the format in rdi, or rbx since 0.2.0), then
//   vsnprintf-like(buf = rsp+0x30, 0x3FF, fmt, va)  -- the call we follow at +70.
const char* kLoggerSig =
    "41 54 55 57 56 53 48 81 EC ?? ?? ?? ?? 48 8D AC 24 ?? ?? ?? ?? 48 89 94 24 ?? ?? ?? ?? "
    "48 89 ?? BA FF 03 00 00 4C 89 84 24 ?? ?? ?? ?? 49 89 C8 48 8D 4C 24 30 "
    "4C 89 8C 24 ?? ?? ?? ?? 49 89 E9 48 89 6C 24 28 E8 ?? ?? ?? ??";

using FormatFn = int (*)(char* buf, size_t size, const char* fmt, va_list args);
FormatFn g_orig_format = nullptr;

std::mutex g_mutex; // guards everything below
std::map<std::string, std::vector<Spot>> g_all; // key -> spots
bool g_known = false;
std::string g_site, g_save;      // g_save is the full path as the game logged it
ULONGLONG g_save_loaded_ms = 0;  // when "save: loaded" was last seen

void (*g_on_key_moved)(const std::string&, const std::string&) = nullptr;

constexpr ULONGLONG kLoadWindowMs = 120000; // a save load and its site load belong together

std::string BaseName(const std::string& path)
{
    size_t p = path.find_last_of("/\\");
    return p == std::string::npos ? path : path.substr(p + 1);
}

std::string Key(const std::string& site, const std::string& save)
{
    return site + " | " + (save.empty() ? std::string("unsaved") : BaseName(save));
}

std::string Clean(std::string s)
{
    for (char& c : s)
        if (c == '\t' || c == '\r' || c == '\n') c = ' ';
    return s;
}

// ---- file ----------------------------------------------------------------------

std::wstring FilePath() { return ModFilePath(L"mod-menu-spots.txt"); }

void LoadFile()
{
    FILE* f = _wfopen(FilePath().c_str(), L"rb");
    if (!f) return;
    char line[1024];
    size_t n = 0;
    while (fgets(line, sizeof line, f)) {
        // key \t name \t x \t z
        char* fields[4] = {};
        char* p = line;
        int i = 0;
        for (; i < 4 && p; ++i) {
            fields[i] = p;
            p = strchr(p, '\t');
            if (p) *p++ = 0;
        }
        if (i < 4 || !fields[3] || line[0] == '#') continue;
        g_all[fields[0]].push_back({ fields[1], atof(fields[2]), atof(fields[3]) });
        ++n;
    }
    fclose(f);
    Log("spots: %zu spot(s) for %zu map/save(s) read", n, g_all.size());
}

void SaveFile()
{
    std::wstring path = FilePath(), tmp = path + L".tmp";
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f) { Log("spots: cannot write the spots file"); return; }
    fputs("# Dirt Town mod menu saved spots: site | save <TAB> name <TAB> x <TAB> z\n", f);
    for (auto& [key, spots] : g_all)
        for (auto& s : spots) fprintf(f, "%s\t%s\t%.3f\t%.3f\n", key.c_str(), s.name.c_str(), s.x, s.z);
    fclose(f);
    MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

// ---- what the game is playing -------------------------------------------------------

void OnSiteLoaded(const std::string& site)
{
    g_known = true;
    g_site = site;
    // A fresh run has no "save: loaded" near its site load.
    if (!g_save_loaded_ms || GetTickCount64() - g_save_loaded_ms > kLoadWindowMs) g_save.clear();
    Log("spots: site '%s', save %s", g_site.c_str(), g_save.empty() ? "(none yet)" : g_save.c_str());
}

void OnSaveLoaded(const std::string& path)
{
    g_save = path;
    g_save_loaded_ms = GetTickCount64();
    Log("spots: save %s loaded (site '%s')", path.c_str(), g_site.c_str());
}

void OnSaveWritten(const std::string& path)
{
    if (!g_known || path == g_save) return;
    // First save of a fresh run, or saved under a new name: bring the spots along.
    std::string from = Key(g_site, g_save), to = Key(g_site, path);
    if (g_on_key_moved) g_on_key_moved(from, to);
    auto it = g_all.find(from);
    if (it != g_all.end() && !it->second.empty()) {
        auto& dst = g_all[to];
        if (dst.empty()) {
            dst = it->second;
            if (g_save.empty()) g_all.erase(from); // the unsaved spots now belong to this save
            SaveFile();
            Log("spots: %zu spot(s) moved from '%s' to '%s'", dst.size(), from.c_str(), to.c_str());
        }
    }
    g_save = path;
}

// Called with every line the game formats. Only a few prefixes interest us.
void Inspect(const char* fmt, const char* out)
{
    if (strncmp(fmt, "site '", 6) == 0) {
        const char* end = strstr(out + 6, "' loaded in ");
        if (end) OnSiteLoaded(std::string(out + 6, end));
    } else if (strncmp(fmt, "save: loaded at tick ", 21) == 0) {
        const char* from = nullptr;
        for (const char* p = strstr(out, " from "); p; p = strstr(p + 1, " from ")) from = p;
        if (from) OnSaveLoaded(from + 6);
    } else if (strncmp(fmt, "save: wrote ", 12) == 0) {
        const char* end = strstr(out + 12, " at tick ");
        if (end) OnSaveWritten(std::string(out + 12, end));
    }
}

int HookedFormat(char* buf, size_t size, const char* fmt, va_list args)
{
    int r = g_orig_format(buf, size, fmt, args);
    if (fmt && buf && size && (fmt[0] == 's') &&
        (strncmp(fmt, "site '", 6) == 0 || strncmp(fmt, "save: ", 6) == 0)) {
        std::lock_guard<std::mutex> lock(g_mutex);
        Inspect(fmt, buf);
    }
    return r;
}

} // namespace

bool SpotsInit()
{
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        LoadFile();
    }
    auto hits = SigFindAll(kLoggerSig);
    if (hits.size() != 1) {
        Log("spots: logger signature matched %zu time(s), need 1 -- spots won't know the map/save", hits.size());
        return false;
    }
    void* fmt = SigRel32(hits[0] + 70);
    if (MH_CreateHook(fmt, (void*)&HookedFormat, (void**)&g_orig_format) != MH_OK || MH_EnableHook(fmt) != MH_OK) {
        Log("spots: could not hook the formatter");
        return false;
    }
    Log("spots: following the game's log through exe+0x%llX", SigRva(fmt));
    return true;
}

void SpotsOnKeyMoved(void (*fn)(const std::string& from, const std::string& to))
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_on_key_moved = fn;
}

bool SpotsCurrentKey(std::string& key)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_known) return false;
    key = Key(g_site, g_save);
    return true;
}

SpotsView SpotsGet()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    SpotsView v;
    v.known = g_known;
    v.site = g_site;
    v.save = g_save.empty() ? "" : BaseName(g_save);
    if (g_known) {
        auto it = g_all.find(Key(g_site, g_save));
        if (it != g_all.end()) v.spots = it->second;
    }
    return v;
}

void SpotsAdd(const std::string& name, double x, double z)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_known) return;
    g_all[Key(g_site, g_save)].push_back({ Clean(name), x, z });
    SaveFile();
}

void SpotsRemove(size_t index)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_all.find(Key(g_site, g_save));
    if (it == g_all.end() || index >= it->second.size()) return;
    it->second.erase(it->second.begin() + index);
    if (it->second.empty()) g_all.erase(it);
    SaveFile();
}

void SpotsRename(size_t index, const std::string& name)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_all.find(Key(g_site, g_save));
    if (it == g_all.end() || index >= it->second.size()) return;
    it->second[index].name = Clean(name);
    SaveFile();
}

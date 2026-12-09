// The forward station's shop (game build 9b728dc85f75).
//
// The game reads data/shop.toml once, the first time anything asks for a price (0x1400B8B30, a
// function-local static): it reads the file (0x1413431C0, the same reader the Mod Loader hooks),
// parses it into a vector of 0x48-byte rows (0x1400B7420: name std::string +0x00, tagline
// std::string +0x20, price float +0x40) and keeps that vector for good.
//  - The board at the station walks that vector and lists each row the site's ship list allows.
//  - An order of a catalog row with a price there is a purchase.
// The stock shop.toml only prices attachments and a few machines. ship.toml already lets the
// dozer, excavator, hauler and the rest be delivered.
//
// So, to sell them, this builds the list again from shop.toml's text plus a row per machine.
// It uses the game's own parser and puts the new vector in place of the old one, on the game's
// thread (the tick, which runs in the same main loop as the board).
//  - The old vector is left in memory (a few KB per change): the game may hold a pointer into it.
//  - Off again: the list is built from shop.toml alone. What you bought stays yours.
//
// The file is read through the reader, so under the Mod Loader its mods' shop rows stay in.
#include "shop.h"
#include "log.h"
#include "sig.h"
#include "imgui.h"
#include <windows.h>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

namespace {

struct GStr { char* p; uint64_t n; union { char buf[16]; uint64_t cap; }; };   // the game's std::string
struct Vec { uint8_t* begin; uint8_t* end; uint8_t* cap; };
constexpr size_t kRow = 0x48;
constexpr size_t kPriceOff = 0x40;

using ReadFn = uintptr_t (*)(const GStr* path, GStr* out);
using ParseFn = void (*)(Vec* out, const GStr* text);
using GetFn = Vec* (*)();
using DirFn = const GStr* (*)();
using DtorFn = void (*)(GStr*);
ReadFn g_read; ParseFn g_parse; GetFn g_get; DirFn g_dir; DtorFn g_dtor;
bool g_ok = false;

// The getter's tail: the path's "/shop.toml", the read, the parse (r8 = the list), the string dtor.
const char* kLoadSig =
    "41 B8 0A 00 00 00 48 8D 15 ?? ?? ?? ?? 48 89 D9 E8 ?? ?? ?? ?? 48 8D 54 24 40 48 89 D9 "
    "48 8D 74 24 40 E8 ?? ?? ?? ?? 84 C0 75 ?? 48 8B 54 24 60 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? "
    "4C 8D 05 ?? ?? ?? ?? 48 89 F2 4C 89 C1 4C 89 44 24 28 E8 ?? ?? ?? ?? 48 89 D9 E8";
// The getter's head: the guard byte test, then lea r8, [the list].
const char* kGetSig = "56 53 48 81 EC 88 00 00 00 0F B6 05 ?? ?? ?? ?? 4C 8D 05";
// In the getter: the empty std::string for the file's text, then call DataDir().
const char* kDirSig = "48 C7 44 24 48 00 00 00 00 E8";

struct Offer { const char* name; const char* display; int def; const char* tagline; int price; };
Offer g_offers[] = {
    { "excavator", "Excavator", 185000, "The digger: bucket, stick and a cab that turns. Another one for the other end of the cut.", 0 },
    { "dozer", "Crawler dozer", 160000, "Pushes the spoil, cuts the grade and pulls out whatever got stuck.", 0 },
    { "large_loader", "Large wheel loader", 150000, "The big bucket: heaps, trucks and the crusher, all day.", 0 },
    { "hauler", "Articulated hauler", 125000, "A full box across ground no truck will cross.", 0 },
    { "truck", "Pickup truck", 38000, "Around the site and back to the station in a hurry.", 0 },
    { "hooklift", "Hooklift truck", 95000, "Picks up a body, carries it and sets it down where it is wanted.", 0 },
    { "tipper", "Tipper body", 22000, "A tipper body for the hooklift: load it, hook it on, tip it where it goes.", 0 },
    { "dirtbike", "Dirt bike", 6500, "Two wheels and a loud engine: the quickest way across the site.", 0 },
    { "wheeled_crusher", "Wheeled crusher", 240000, "Rock in, gravel out: a crusher on wheels for where the rock is.", 0 },
    { "feeder", "Track feeder", 90000, "Tip into it and it feeds the crusher at a steady rate.", 0 },
};
constexpr int kOffers = (int)(sizeof g_offers / sizeof g_offers[0]);

std::mutex g_mx;            // what follows, between the menu and the tick
bool g_machines = false;    // sell the game's machines (menu)
bool g_free = false;        // every price $0 (menu)
bool g_dirty = false;       // build the list again on the next tick
bool g_changed = false;     // the list in force is ours, not the game's own
char g_status[160] = "";

void SetStatus(const char* fmt, ...)
{
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    std::lock_guard<std::mutex> lock(g_mx);
    memcpy(g_status, buf, sizeof buf);
}

std::wstring IniPath() { return ModFilePath(L"mod-menu-settings.ini"); }

void Save()
{
    auto ini = IniPath();
    WritePrivateProfileStringW(L"shop", L"machines", g_machines ? L"1" : L"0", ini.c_str());
    WritePrivateProfileStringW(L"shop", L"free", g_free ? L"1" : L"0", ini.c_str());
    for (auto& o : g_offers) {
        wchar_t key[64], val[32];
        swprintf(key, 64, L"price_%hs", o.name);
        swprintf(val, 32, L"%d", o.price);
        WritePrivateProfileStringW(L"shop", key, val, ini.c_str());
    }
}

void Load()
{
    auto ini = IniPath();
    g_machines = GetPrivateProfileIntW(L"shop", L"machines", 0, ini.c_str()) != 0;
    g_free = GetPrivateProfileIntW(L"shop", L"free", 0, ini.c_str()) != 0;
    for (auto& o : g_offers) {
        wchar_t key[64];
        swprintf(key, 64, L"price_%hs", o.name);
        int v = (int)GetPrivateProfileIntW(L"shop", key, o.def, ini.c_str());
        o.price = v < 0 ? o.def : v;
    }
}

// shop.toml as the game reads it (the Mod Loader's additions included).
bool ReadShop(std::string& text)
{
    const GStr* dir = g_dir();
    if (!dir || !dir->p) return false;
    std::string path(dir->p, dir->n);
    path += "/shop.toml";
    GStr in{};
    in.p = path.data(); in.n = path.size(); in.cap = path.size();
    GStr out{};
    out.p = out.buf; out.n = 0;
    bool ok = (g_read(&in, &out) & 0xFF) != 0;
    if (ok && out.p) text.assign(out.p, out.n);
    g_dtor(&out);
    return ok;
}

bool HasRow(const std::string& text, const char* name)
{
    std::string head = std::string("[") + name + "]";
    if (text.compare(0, head.size(), head) == 0) return true;
    return text.find("\n" + head) != std::string::npos;
}

// Game thread only.
void Rebuild(bool machines, bool free_all, const int* prices)
{
    Vec* list = g_get();                 // also makes the game load its own list first
    std::string text;
    if (!ReadShop(text)) {
        SetStatus("shop.toml could not be read: the shop is unchanged");
        Log("shop: shop.toml could not be read, nothing changed");
        return;
    }
    int added = 0;
    if (machines) {
        if (!text.empty() && text.back() != '\n') text += '\n';
        for (int i = 0; i < kOffers; ++i) {
            if (HasRow(text, g_offers[i].name)) continue;   // the game or a mod already sells it
            char row[256];
            snprintf(row, sizeof row, "[%s]\nprice = %d.0\ntagline = \"%s\"\n", g_offers[i].name, prices[i], g_offers[i].tagline);
            text += row;
            ++added;
        }
    }
    GStr t{};
    t.p = text.data(); t.n = text.size(); t.cap = text.size();
    Vec fresh{};
    g_parse(&fresh, &t);
    size_t rows = fresh.begin ? (size_t)(fresh.end - fresh.begin) / kRow : 0;
    if (rows == 0) {
        SetStatus("the game could not read the new list: the shop is unchanged");
        Log("shop: the new list parsed to nothing, the old one stays");
        return;
    }
    if (free_all)
        for (uint8_t* p = fresh.begin; p < fresh.end; p += kRow) *(float*)(p + kPriceOff) = 0.f;
    *list = fresh;                       // the old vector stays allocated (see the top of the file)
    g_changed = machines || free_all;
    SetStatus("%zu items on the station's list%s%s", rows,
             added ? (", " + std::to_string(added) + " machines added").c_str() : "", free_all ? ", all free" : "");
    Log("shop: list built again, %zu rows, %d machine(s) added%s", rows, added, free_all ? ", every price 0" : "");
}

} // namespace

bool ShopInit()
{
    Load();
    auto hits = SigFindAll(kLoadSig);
    if (hits.size() != 1) {
        Log("shop: %zu match(es) for the shop loader, need exactly 1 -- shop features off", hits.size());
        return false;
    }
    uint8_t* h = hits[0];
    if (memcmp(SigRel32(h + 9), "/shop.toml", 11) != 0) {
        Log("shop: the shop loader does not read /shop.toml -- shop features off");
        return false;
    }
    uint8_t* list = SigRel32(h + 63);
    auto get = SigFindIn(kGetSig, h - 0x200, h);
    if (get.size() != 1 || SigRel32(get[0] + 19) != list) {
        Log("shop: the shop list's getter was not found -- shop features off");
        return false;
    }
    auto dir = SigFindIn(kDirSig, get[0], h);
    if (dir.size() != 1) {
        Log("shop: the data folder routine was not found -- shop features off");
        return false;
    }
    g_read = (ReadFn)SigRel32(h + 35);
    g_parse = (ParseFn)SigRel32(h + 79);
    g_dtor = (DtorFn)SigRel32(h + 87);
    g_get = (GetFn)get[0];
    g_dir = (DirFn)SigRel32(dir[0] + 10);
    g_ok = true;
    std::lock_guard<std::mutex> lock(g_mx);
    g_dirty = g_machines || g_free;
    Log("shop: list getter at exe+0x%llX%s", SigRva(get[0]), g_dirty ? ", settings applied on the first tick" : "");
    return true;
}

void ShopOnTick(void*)
{
    if (!g_ok) return;
    bool machines, free_all;
    int prices[kOffers];
    {
        std::lock_guard<std::mutex> lock(g_mx);
        if (!g_dirty) return;
        g_dirty = false;
        machines = g_machines;
        free_all = g_free;
        for (int i = 0; i < kOffers; ++i) prices[i] = g_offers[i].price;
        if (!machines && !free_all && !g_changed) return;   // the game's own list is in force
    }
    Rebuild(machines, free_all, prices);
}

void ShopUI()
{
    ImGui::SeparatorText("Shop");
    if (!g_ok) {
        ImGui::TextDisabled("Not available: this game version has different shop code (see the log).");
        return;
    }
    std::lock_guard<std::mutex> lock(g_mx);
    if (ImGui::Checkbox("Sell the game's machines at the station", &g_machines)) { g_dirty = true; Save(); }
    ImGui::SetItemTooltip("Puts the machines the game has but never sells on the forward station's board:\n"
                          "excavator, dozer, loader, hauler, pickup, hooklift, tipper, dirt bike, crusher, feeder.\n"
                          "Buy as many as you like. Off, they leave the shop again; what you bought stays yours.");
    if (g_machines && ImGui::TreeNode("Prices")) {
        bool edited = false;
        for (auto& o : g_offers) {
            ImGui::SetNextItemWidth(120);
            if (ImGui::InputInt(o.display, &o.price, 0, 0)) { if (o.price < 0) o.price = 0; edited = true; }
        }
        if (edited) Save();
        if (ImGui::Button("Apply prices")) g_dirty = true;
        ImGui::SameLine();
        if (ImGui::Button("Defaults")) { for (auto& o : g_offers) o.price = o.def; Save(); g_dirty = true; }
        ImGui::TreePop();
    }
    if (ImGui::Checkbox("Everything is free", &g_free)) { g_dirty = true; Save(); }
    ImGui::SetItemTooltip("Every price on the station's board is $0 while this is on.");
    if (*g_status) ImGui::TextDisabled("%s", g_status);
    ImGui::TextDisabled("Changes show the next time the station's board opens.");
}

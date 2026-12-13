// Drilling and dynamite.
//
// rock.toml's [belt] (the drill and the charges) and [blast] are read into the site when it loads,
// by a reader the site loader calls with both blocks:
//   lea rdx, [r14+BLAST]; lea r9, [r14+BELT]; mov rcx, rsi; lea r8, [r14+..]; call READER
// (9b728dc85f75: BLAST 0x59D8, BELT 0x114FC; 0.2.0 5c25db8fe242: 0x5B48 and 0x1179C).
// In the blocks:
//   [belt]  reach +0, depth +4, drill_s +8, fire_s +0x14, safe_m +0x18, max_charges +0x1C (int)
//   [blast] radius +0, throw_speed +4, crater_radius +0x2C, crater_depth +0x30, launch_max +0x4C
// Each field is checked in the reader: a load of [block+REL] just before lea rdx, [the name].
// While a setting is on it is written every tick (a site that loads gets the file's figures again);
// the figures the site had are kept and put back when it goes off.
#include "blast.h"
#include "game.h"
#include "log.h"
#include "sig.h"
#include "imgui.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

namespace {

enum Field { F_REACH, F_DEPTH, F_DRILL, F_FIRE, F_SAFE, F_CHARGES, F_RADIUS, F_THROW, F_CRATER_R, F_CRATER_D, F_LAUNCH, F_COUNT };
enum Block { BELT, BLAST };
struct FieldInfo { const char* name; Block block; uint32_t rel; bool is_int; bool ok; uint32_t off; };
FieldInfo g_f[F_COUNT] = {
    { "reach", BELT, 0x00, false },
    { "depth", BELT, 0x04, false },
    { "drill_s", BELT, 0x08, false },
    { "fire_s", BELT, 0x14, false },
    { "safe_m", BELT, 0x18, false },
    { "max_charges", BELT, 0x1C, true },
    { "radius", BLAST, 0x00, false },
    { "throw_speed", BLAST, 0x04, false },
    { "crater_radius", BLAST, 0x2C, false },
    { "crater_depth", BLAST, 0x30, false },
    { "launch_max", BLAST, 0x4C, false },
};

// The reader's call, with the site in r14 or (2026-12-13 build) in r12; where BLAST, BELT and the call's rel32 are.
struct ReaderCall { const char* sig; int blast_at, belt_at, call_at; };
const ReaderCall kReaderCalls[] = {
    { "49 8D 96 ?? ?? ?? ?? 4D 8D 8E ?? ?? ?? ?? 48 89 F1 4D 8D 86 ?? ?? ?? ?? E8", 3, 10, 25 },
    { "49 8D 94 24 ?? ?? ?? ?? 4D 8D 8C 24 ?? ?? ?? ?? 48 89 F1 4D 8D 84 24 ?? ?? ?? ?? E8", 4, 12, 28 },
};

// In the reader: lea rdx, [rip+NAME] (48 8D 15), with a load of the field shortly before it:
// vmovss xmm2, [reg+REL] (C5 FA 10 modrm [disp8]) or mov r8d, [reg+REL] (44 8B modrm disp8).
bool CheckField(const FieldInfo& f, uint8_t* reader)
{
    for (uint8_t* lea : SigFindIn("48 8D 15", reader, reader + 0x800)) {
        const char* s = (const char*)SigRel32(lea + 3);
        if (IsBadReadPtr(s, strlen(f.name) + 1) || strcmp(s, f.name)) continue;
        char pat[2][32];
        if (f.rel == 0) {
            snprintf(pat[0], sizeof pat[0], "C5 FA 10 17");   // [rdi]
            snprintf(pat[1], sizeof pat[1], "C5 FA 10 13");   // [rbx]
        } else {
            snprintf(pat[0], sizeof pat[0], "C5 FA 10 ?? %02X", f.rel);
            snprintf(pat[1], sizeof pat[1], "44 8B ?? %02X", f.rel);
        }
        for (auto* p : pat)
            if (!SigFindIn(p, lea - 12, lea).empty()) return true;
    }
    return false;
}

std::mutex g_mx;
bool g_any_ok = false;

// settings (menu)
bool g_on_charges = false;   int g_charges = 50;
bool g_on_fire = false;      float g_fire = 0.f;
bool g_on_safe = false;      float g_safe = 0.f;
bool g_on_drill = false;     float g_drill_mult = 4.f;   // 1x .. 50x (50 = instant)
bool g_on_depth = false;     float g_depth = 3.f;
bool g_on_reach = false;     float g_reach = 5.f;
bool g_on_blast = false;     float g_blast_mult = 2.f;   // radius and craters
bool g_on_throw = false;     float g_throw_mult = 2.f;   // throw speed and launch limit

// what the site had (game thread)
void* g_site = nullptr;
int g_last_tick = 0;
bool g_have_orig = false;
float g_orig[F_COUNT];
bool g_written[F_COUNT];
float g_seen[F_COUNT];       // what the site has now, for the menu
bool g_in_site = false;
ULONGLONG g_seen_ms = 0;

std::wstring IniPath() { return ModFilePath(L"mod-menu-settings.ini"); }
void SaveF(const wchar_t* k, float v) { wchar_t b[32]; swprintf(b, 32, L"%.3f", v); WritePrivateProfileStringW(L"blasting", k, b, IniPath().c_str()); }
float LoadF(const wchar_t* k, float d) { wchar_t b[32]; GetPrivateProfileStringW(L"blasting", k, L"", b, 32, IniPath().c_str()); return *b ? (float)_wtof(b) : d; }
void SaveB(const wchar_t* k, bool v) { WritePrivateProfileStringW(L"blasting", k, v ? L"1" : L"0", IniPath().c_str()); }
bool LoadB(const wchar_t* k) { return GetPrivateProfileIntW(L"blasting", k, 0, IniPath().c_str()) != 0; }

void Save()
{
    SaveB(L"charges_on", g_on_charges); SaveF(L"charges", (float)g_charges);
    SaveB(L"fire_on", g_on_fire); SaveF(L"fire_s", g_fire);
    SaveB(L"safe_on", g_on_safe); SaveF(L"safe_m", g_safe);
    SaveB(L"drill_on", g_on_drill); SaveF(L"drill_speed", g_drill_mult);
    SaveB(L"depth_on", g_on_depth); SaveF(L"depth", g_depth);
    SaveB(L"reach_on", g_on_reach); SaveF(L"reach", g_reach);
    SaveB(L"blast_on", g_on_blast); SaveF(L"blast_size", g_blast_mult);
    SaveB(L"throw_on", g_on_throw); SaveF(L"throw", g_throw_mult);
}
void Load()
{
    g_on_charges = LoadB(L"charges_on"); g_charges = (int)LoadF(L"charges", 50.f);
    g_on_fire = LoadB(L"fire_on"); g_fire = LoadF(L"fire_s", 0.f);
    g_on_safe = LoadB(L"safe_on"); g_safe = LoadF(L"safe_m", 0.f);
    g_on_drill = LoadB(L"drill_on"); g_drill_mult = LoadF(L"drill_speed", 4.f);
    g_on_depth = LoadB(L"depth_on"); g_depth = LoadF(L"depth", 3.f);
    g_on_reach = LoadB(L"reach_on"); g_reach = LoadF(L"reach", 5.f);
    g_on_blast = LoadB(L"blast_on"); g_blast_mult = LoadF(L"blast_size", 2.f);
    g_on_throw = LoadB(L"throw_on"); g_throw_mult = LoadF(L"throw", 2.f);
}

float Get(uint8_t* s, int i) { return g_f[i].is_int ? (float)*(int*)(s + g_f[i].off) : *(float*)(s + g_f[i].off); }
void Put(uint8_t* s, int i, float v)
{
    if (g_f[i].is_int) *(int*)(s + g_f[i].off) = (int)lroundf(v);
    else *(float*)(s + g_f[i].off) = v;
}

} // namespace

bool BlastInit()
{
    Load();
    int ok = 0;
    const ReaderCall* rc = nullptr;
    uint8_t* call = nullptr;
    for (const auto& v : kReaderCalls) {
        auto hits = SigFindAll(v.sig);
        if (hits.size() == 1) { rc = &v; call = hits[0]; break; }
    }
    if (!rc) {
        Log("blasting: the rock.toml reader's call was not found -- off");
        return false;
    }
    uint32_t base[2];
    base[BLAST] = SigU32(call + rc->blast_at);
    base[BELT] = SigU32(call + rc->belt_at);
    uint8_t* reader = SigRel32(call + rc->call_at);
    if (!SigInCode(reader, 0x800)) {
        Log("blasting: the rock.toml reader's address is outside the game's code -- off");
        return false;
    }
    Log("blasting: [belt] at site+0x%X, [blast] at site+0x%X, reader exe+0x%llX", base[BELT], base[BLAST],
        SigRva(reader));
    for (auto& f : g_f) {
        f.off = base[f.block] + f.rel;
        f.ok = base[f.block] > 0x1000 && base[f.block] < 0x40000 && CheckField(f, reader);
        if (f.ok) ++ok;
        else Log("blasting: %s not found at site+0x%X -- that setting is off", f.name, f.off);
    }
    g_any_ok = ok > 0;
    Log("blasting: %d of %d figures found", ok, (int)F_COUNT);
    return g_any_ok;
}

void BlastOnTick(void* state)
{
    if (!g_any_ok || !state) return;
    auto* s = (uint8_t*)state;
    uint32_t tick_off = GameTickOffset();
    int tick = tick_off ? *(int*)(s + tick_off) : 0;   // only to notice a site loading again
    std::lock_guard<std::mutex> lock(g_mx);
    // A new site, or the same one loaded again: it has the file's figures, keep those.
    if (state != g_site || tick < g_last_tick) {
        g_site = state;
        g_have_orig = false;
    }
    g_last_tick = tick;
    if (!g_have_orig) {
        for (int i = 0; i < F_COUNT; ++i) { g_orig[i] = g_f[i].ok ? Get(s, i) : 0.f; g_written[i] = false; }
        g_have_orig = true;
    }
    float want[F_COUNT];
    bool on[F_COUNT] = {};
    auto set = [&](int i, bool o, float v) { on[i] = o; want[i] = v; };
    set(F_CHARGES, g_on_charges, (float)g_charges);
    set(F_FIRE, g_on_fire, g_fire);
    set(F_SAFE, g_on_safe, g_safe);
    set(F_DRILL, g_on_drill, g_drill_mult >= 50.f ? 0.05f : g_orig[F_DRILL] / std::max(g_drill_mult, 1.f));
    set(F_DEPTH, g_on_depth, g_depth);
    set(F_REACH, g_on_reach, g_reach);
    set(F_RADIUS, g_on_blast, g_orig[F_RADIUS] * g_blast_mult);
    set(F_CRATER_R, g_on_blast, g_orig[F_CRATER_R] * g_blast_mult);
    set(F_CRATER_D, g_on_blast, g_orig[F_CRATER_D] * g_blast_mult);
    set(F_THROW, g_on_throw, g_orig[F_THROW] * g_throw_mult);
    set(F_LAUNCH, g_on_throw, g_orig[F_LAUNCH] * g_throw_mult);
    for (int i = 0; i < F_COUNT; ++i) {
        if (!g_f[i].ok) continue;
        if (on[i]) { Put(s, i, want[i]); g_written[i] = true; }
        else if (g_written[i]) { Put(s, i, g_orig[i]); g_written[i] = false; }
        g_seen[i] = Get(s, i);
    }
    g_in_site = true;
    g_seen_ms = GetTickCount64();
}

void BlastUI()
{
    ImGui::SeparatorText("Drilling and dynamite");
    if (!g_any_ok) {
        ImGui::TextDisabled("Not available: this game version keeps these elsewhere (see the log).");
        return;
    }
    std::lock_guard<std::mutex> lock(g_mx);
    bool in_site = g_in_site && GetTickCount64() - g_seen_ms < 1000;
    if (!in_site) ImGui::TextDisabled("Load into a site to see the game's figures.");
    bool changed = false;
    auto row = [&](int f, bool* on, const char* label, const char* tip) {
        ImGui::BeginDisabled(!g_f[f].ok);
        changed |= ImGui::Checkbox(label, on);
        ImGui::EndDisabled();
        if (tip) ImGui::SetItemTooltip("%s", tip);
        if (in_site && g_f[f].ok) {
            ImGui::SameLine();
            if (g_f[f].is_int) ImGui::TextDisabled("(now %d, game %d)", (int)g_seen[f], (int)g_orig[f]);
            else ImGui::TextDisabled("(now %.2f, game %.2f)", g_seen[f], g_orig[f]);
        }
        if (*on && g_f[f].ok) ImGui::Indent();
        return *on && g_f[f].ok;
    };
    auto end = [&](bool shown) { if (shown) ImGui::Unindent(); };
    const float w = 200;

    bool r = row(F_CHARGES, &g_on_charges, "More charges at once", "The game lets 3 charges stand at once.");
    if (r) { ImGui::SetNextItemWidth(w); changed |= ImGui::SliderInt("Charges", &g_charges, 1, 200); }
    end(r);
    r = row(F_FIRE, &g_on_fire, "Firing delay", "Seconds from pressing fire to the blast (rock.toml fire_s).");
    if (r) { ImGui::SetNextItemWidth(w); changed |= ImGui::SliderFloat("Delay", &g_fire, 0.f, 10.f, "%.1f s"); }
    end(r);
    r = row(F_SAFE, &g_on_safe, "Safety distance", "How far you must stand from the charges to fire (rock.toml safe_m).");
    if (r) { ImGui::SetNextItemWidth(w); changed |= ImGui::SliderFloat("Distance", &g_safe, 0.f, 50.f, "%.0f m"); }
    end(r);
    r = row(F_DRILL, &g_on_drill, "Faster drilling", "How fast a hole is drilled (rock.toml drill_s).");
    if (r) {
        ImGui::SetNextItemWidth(w);
        changed |= ImGui::SliderFloat("Drill speed", &g_drill_mult, 1.f, 50.f, g_drill_mult >= 50.f ? "instant" : "%.1fx", ImGuiSliderFlags_Logarithmic);
    }
    end(r);
    r = row(F_DEPTH, &g_on_depth, "Hole depth", "How deep a drilled hole goes (rock.toml depth).");
    if (r) { ImGui::SetNextItemWidth(w); changed |= ImGui::SliderFloat("Depth", &g_depth, 0.5f, 10.f, "%.1f m"); }
    end(r);
    r = row(F_REACH, &g_on_reach, "Drill reach", "How far from you a hole can be drilled (rock.toml reach).");
    if (r) { ImGui::SetNextItemWidth(w); changed |= ImGui::SliderFloat("Reach", &g_reach, 1.f, 20.f, "%.1f m"); }
    end(r);
    r = row(F_RADIUS, &g_on_blast, "Bigger blasts", "Multiplies the blast radius and the crater it leaves.");
    if (r) { ImGui::SetNextItemWidth(w); changed |= ImGui::SliderFloat("Blast size", &g_blast_mult, 0.25f, 5.f, "%.2fx"); }
    end(r);
    r = row(F_THROW, &g_on_throw, "Harder throws", "Multiplies how fast the rock is thrown, and its top speed.");
    if (r) { ImGui::SetNextItemWidth(w); changed |= ImGui::SliderFloat("Throw", &g_throw_mult, 0.25f, 5.f, "%.2fx"); }
    end(r);
    if (changed) Save();
    ImGui::TextDisabled("Off again: the site's own figures come back.");
}

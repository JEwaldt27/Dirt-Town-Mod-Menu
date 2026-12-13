// Weather and time of day (game build 9b728dc85f75; 0.2.0 5c25db8fe242 has the same fields 0x18 lower,
// so the offsets below are 9b728dc85f75's and the code applies the shift it reads from the routine).
//
// Weather lives in the site (the tick's state), set by the season routine 0x140CB3EF0
// (site, season 0 summer / 1 fall / 2 winter / 3 spring), which logs "season: %s chosen at tick ...":
//   +0x88C season (byte)        +0x814 air temperature (C)    +0x868 rain (mm/h)
//   +0x80C snowfall (m/h)       +0x86C ground wetness (0..1)   +0x95C a shower or snow spell is on
// The game's own "site_set weather" row writes the same fields, so holding them every tick is what the
// game does for a site that sets its weather.
//
// The sun: 0x140BE8DD0 (out, look, seconds, x) turns the hour into the light's direction. look is the
// renderer's copy of look.toml: +0x00 sun.hour, +0x0C sun.day_minutes (0: the sun stands still),
// +0x71C a mode (1: the hour at +0x720), +0x72C the site's own hour (NaN: none).
// It is hooked, and when the menu sets the hour it gets a copy of look with mode 1 and our hour, so the
// game's settings are never written.
#include "weather.h"
#include "log.h"
#include "sig.h"
#include "imgui.h"
#include <windows.h>
#include <MinHook.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

namespace {

// ---- the season routine and the site's weather fields
const char* kSeasonSig =
    "53 48 83 C4 80 C5 F8 11 74 24 50 C5 F8 11 7C 24 60 C5 78 11 44 24 70 C5 E8 57 D2 "
    "44 0F B6 C2 88 91 ?? ?? 00 00 49 6B C0 2C C6 81 ?? ?? 00 00 01";
// Instructions the routine must hold for the offsets to be right: a pattern with %02X %02X for the
// offset's two low bytes, and the field's offset in 9b728dc85f75.
struct SeasonCheck { const char* fmt; uint32_t off; };
const SeasonCheck kSeasonChecks[] = {
    { "88 91 %02X %02X 00 00", 0x88C },                   // mov [rcx+SEASON], dl       season
    { "C5 FA 11 81 %02X %02X 00 00", 0x814 },             // vmovss [rcx+TEMP], xmm0    temperature
    { "C7 81 %02X %02X 00 00 00 00 00 00", 0x868 },       // mov dword [rcx+RAIN], 0    rain
    { "C7 81 %02X %02X 00 00 00 00 00 00", 0x80C },       // mov dword [rcx+SNOW], 0    snowfall
    { "C5 FA 11 89 %02X %02X 00 00", 0x86C },             // vmovss [rcx+WET], xmm1     wetness
    { "C6 81 %02X %02X 00 00 00", 0x95C },                // mov byte [rcx+SPELL], 0    spell
};
constexpr uint32_t kSeason0 = 0x88C;
uint32_t kSeason = 0x88C, kTemp = 0x814, kRain = 0x868, kSnow = 0x80C, kWet = 0x86C, kSpell = 0x95C;
using SeasonFn = void (*)(void* site, uint8_t season);
SeasonFn g_choose = nullptr;

// ---- the sun
const char* kSunSig = "8B 82 ?? ?? 00 00 48 89 CE 48 89 D3 83 F8 01 0F 84 ?? ?? ?? ?? C5 FA 10 82 ?? ?? 00 00 C5 F8 2E C0 0F 8A";
constexpr size_t kSunHead = 0x56;      // from the function's start to the signature
// look's fields, as in 9b728dc85f75 and 0.2.0 5c25db8fe242; the 2026-12-13 build has them all 8 higher.
// The mode's offset is read from the routine and the rest follow it.
uint32_t kLookMode = 0x71C, kLookFixed = 0x720, kLookLen2 = 0x724, kLookSite = 0x72C;
size_t kLookCopy = 0x740;    // what the routine reads of look (its highest field is the site's hour)
using SunFn = void* (*)(void* out, uint8_t* look, float seconds, float x);
SunFn g_orig_sun = nullptr;

const char* kSeasons[] = { "Summer", "Fall", "Winter", "Spring" };

std::mutex g_mx;   // everything below, between the menu, the tick and the renderer
bool g_season_ok = false, g_sun_ok = false;

// weather (menu)
int g_season_pick = 0;
bool g_season_req = false;
bool g_hold = false;
float g_temp = 18.f, g_rain = 0.f, g_snow = 0.f, g_wet = 0.1f;
bool g_hold_wet = false;
// weather (seen by the tick)
bool g_seen = false;
ULONGLONG g_seen_ms = 0;
int g_now_season = 0;
float g_now_temp = 0, g_now_rain = 0, g_now_snow = 0, g_now_wet = 0;

// time (menu): 0 the game's own, 1 held at an hour, 2 a day and night cycle
int g_time_mode = 0;
float g_hour = 12.f;             // held hour, or the cycle's hour at g_cycle_from
float g_day_minutes = 24.f;      // a whole day in real minutes, in the cycle
ULONGLONG g_cycle_from = 0;
float g_game_hour = NAN;         // the hour the game would show, seen in the sun hook

std::wstring IniPath() { return ModFilePath(L"mod-menu-settings.ini"); }

void SaveFloat(const wchar_t* key, float v)
{
    wchar_t buf[32];
    swprintf(buf, 32, L"%.3f", v);
    WritePrivateProfileStringW(L"world", key, buf, IniPath().c_str());
}
float LoadFloat(const wchar_t* key, float def)
{
    wchar_t buf[32];
    GetPrivateProfileStringW(L"world", key, L"", buf, 32, IniPath().c_str());
    return *buf ? (float)_wtof(buf) : def;
}
void Save()
{
    auto ini = IniPath();
    WritePrivateProfileStringW(L"world", L"hold_weather", g_hold ? L"1" : L"0", ini.c_str());
    WritePrivateProfileStringW(L"world", L"hold_wetness", g_hold_wet ? L"1" : L"0", ini.c_str());
    SaveFloat(L"temperature", g_temp);
    SaveFloat(L"rain", g_rain);
    SaveFloat(L"snowfall", g_snow);
    SaveFloat(L"wetness", g_wet);
    wchar_t m[8];
    swprintf(m, 8, L"%d", g_time_mode);
    WritePrivateProfileStringW(L"world", L"time_mode", m, ini.c_str());
    SaveFloat(L"hour", g_hour);
    SaveFloat(L"day_minutes", g_day_minutes);
}
void Load()
{
    auto ini = IniPath();
    g_hold = GetPrivateProfileIntW(L"world", L"hold_weather", 0, ini.c_str()) != 0;
    g_hold_wet = GetPrivateProfileIntW(L"world", L"hold_wetness", 0, ini.c_str()) != 0;
    g_temp = LoadFloat(L"temperature", 18.f);
    g_rain = LoadFloat(L"rain", 0.f);
    g_snow = LoadFloat(L"snowfall", 0.f);
    g_wet = LoadFloat(L"wetness", 0.1f);
    g_time_mode = (int)GetPrivateProfileIntW(L"world", L"time_mode", 0, ini.c_str());
    if (g_time_mode < 0 || g_time_mode > 2) g_time_mode = 0;
    g_hour = fmodf(LoadFloat(L"hour", 12.f), 24.f);
    if (g_hour < 0) g_hour += 24.f;
    g_day_minutes = LoadFloat(L"day_minutes", 24.f);
    if (g_day_minutes < 1.f) g_day_minutes = 1.f;
    g_cycle_from = GetTickCount64();
}

float Wrap24(float h)
{
    h = fmodf(h, 24.f);
    return h < 0 ? h + 24.f : h;
}

// The cycle's hour now. Caller holds g_mx.
float CycleHour()
{
    double minutes = (double)(GetTickCount64() - g_cycle_from) / 60000.0;
    return Wrap24(g_hour + (float)(minutes / g_day_minutes * 24.0));
}

// The hour the game itself would use (the sun routine's own sums).
float GameHour(const uint8_t* look, float seconds)
{
    int mode = *(const int*)(look + kLookMode);
    if (mode == 1) return Wrap24(*(const float*)(look + kLookFixed));
    float h = *(const float*)(look + kLookSite);
    if (std::isnan(h)) h = *(const float*)look;
    float len = mode == 2 ? *(const float*)(look + kLookLen2) : *(const float*)(look + 0xC);
    if (len > 0) h += seconds * 24.f / (len * 60.f);
    return Wrap24(h);
}

void* HookedSun(void* out, uint8_t* look, float seconds, float x)
{
    int mode;
    float hour = 0;
    {
        std::lock_guard<std::mutex> lock(g_mx);
        g_game_hour = GameHour(look, seconds);
        mode = g_time_mode;
        if (mode == 1) hour = g_hour;
        else if (mode == 2) hour = CycleHour();
    }
    if (mode == 0) return g_orig_sun(out, look, seconds, x);
    alignas(16) static thread_local uint8_t copy[0x1000];   // kLookCopy of it is used
    memcpy(copy, look, kLookCopy);
    *(int*)(copy + kLookMode) = 1;
    *(float*)(copy + kLookFixed) = hour;
    return g_orig_sun(out, copy, seconds, x);
}

struct Preset { const char* name; float temp, rain, snow; };
const Preset kPresets[] = {
    { "Clear", 20.f, 0.f, 0.f },
    { "Shower", 14.f, 4.f, 0.f },
    { "Downpour", 12.f, 16.f, 0.f },
    { "Snow", -4.f, 0.f, 0.02f },
    { "Blizzard", -12.f, 0.f, 0.08f },
};

} // namespace

bool WeatherInit()
{
    Load();
    auto s = SigFindAll(kSeasonSig);
    if (s.size() == 1) {
        // The season field's offset gives the shift from 9b728dc85f75; every field must be there with it.
        int32_t shift = (int32_t)SigU32(s[0] + 33) - (int32_t)kSeason0;
        bool all = shift > -0x400 && shift < 0x400;
        for (const auto& c : kSeasonChecks) {
            if (!all) break;
            uint32_t off = c.off + shift;
            if (off > 0xFFFF) { all = false; break; }
            char pat[64];
            snprintf(pat, sizeof pat, c.fmt, off & 0xFF, (off >> 8) & 0xFF);
            all = SigFindIn(pat, s[0], s[0] + 0x670).size() >= 1;
        }
        if (all) {
            kSeason = 0x88C + shift; kTemp = 0x814 + shift; kRain = 0x868 + shift;
            kSnow = 0x80C + shift; kWet = 0x86C + shift; kSpell = 0x95C + shift;
            g_choose = (SeasonFn)s[0];
            g_season_ok = true;
            Log("weather: season routine at exe+0x%llX, season at site+0x%X", SigRva(s[0]), kSeason);
        } else Log("weather: the season routine looks different -- weather off");
    } else Log("weather: %zu match(es) for the season routine, need exactly 1 -- weather off", s.size());

    auto sun = SigFindAll(kSunSig);
    bool sun_ok = false;
    if (sun.size() == 1 && !memcmp(sun[0] - kSunHead, "\x55\x57\x56\x53\x48\x81\xEC", 7)) {
        uint32_t mode = SigU32(sun[0] + 2);
        char pat[40];
        // vmovss xmm0, [rdx+FIXED] somewhere in the routine
        snprintf(pat, sizeof pat, "C5 FA 10 82 %02X %02X 00 00", (mode + 4) & 0xFF, ((mode + 4) >> 8) & 0xFF);
        if (mode > 0x400 && mode < 0xF00 && SigU32(sun[0] + 25) == mode + 0x10 &&
            !SigFindIn(pat, sun[0] - kSunHead, sun[0] + 0x800).empty()) {
            kLookMode = mode; kLookFixed = mode + 4; kLookLen2 = mode + 8; kLookSite = mode + 0x10;
            kLookCopy = (kLookSite + 4 + 0xF) & ~(size_t)0xF;
            sun_ok = true;
        }
    }
    if (sun_ok) {
        uint8_t* fn = sun[0] - kSunHead;
        if (MH_CreateHook(fn, (void*)&HookedSun, (void**)&g_orig_sun) == MH_OK && MH_EnableHook(fn) == MH_OK) {
            g_sun_ok = true;
            Log("weather: sun at exe+0x%llX, look mode +0x%X", SigRva(fn), kLookMode);
        } else Log("weather: could not hook the sun -- time of day off");
    } else Log("weather: the sun routine was not found (%zu match(es)) -- time of day off", sun.size());
    return g_season_ok || g_sun_ok;
}

void WeatherOnTick(void* state)
{
    if (!g_season_ok || !state) return;
    auto* s = (uint8_t*)state;
    bool req, hold, hold_wet;
    int pick;
    float temp, rain, snow, wet;
    {
        std::lock_guard<std::mutex> lock(g_mx);
        req = g_season_req; g_season_req = false;
        pick = g_season_pick; hold = g_hold; hold_wet = g_hold_wet;
        temp = g_temp; rain = g_rain; snow = g_snow; wet = g_wet;
    }
    if (req) {
        g_choose(state, (uint8_t)pick);
        Log("weather: season set to %s", kSeasons[pick]);
    }
    if (hold) {
        *(float*)(s + kTemp) = temp;
        *(float*)(s + kRain) = rain;
        *(float*)(s + kSnow) = snow;
        *(uint8_t*)(s + kSpell) = (rain > 0 || snow > 0) ? 1 : 0;
        if (hold_wet) *(float*)(s + kWet) = wet;
    }
    std::lock_guard<std::mutex> lock(g_mx);
    g_seen = true;
    g_seen_ms = GetTickCount64();
    g_now_season = *(uint8_t*)(s + kSeason) & 3;
    g_now_temp = *(float*)(s + kTemp);
    g_now_rain = *(float*)(s + kRain);
    g_now_snow = *(float*)(s + kSnow);
    g_now_wet = *(float*)(s + kWet);
}

void WeatherUI()
{
    std::lock_guard<std::mutex> lock(g_mx);
    bool in_site = g_seen && GetTickCount64() - g_seen_ms < 1000;

    ImGui::SeparatorText("Weather");
    if (!g_season_ok) {
        ImGui::TextDisabled("Not available: this game version has different weather code (see the log).");
    } else {
        if (in_site)
            ImGui::Text("Now: %s, %.1f C, rain %.1f mm/h, snow %.2f m/h, wetness %.2f", kSeasons[g_now_season],
                        g_now_temp, g_now_rain, g_now_snow, g_now_wet);
        else
            ImGui::TextDisabled("Load into a site to change the weather.");
        ImGui::BeginDisabled(!in_site);
        ImGui::SetNextItemWidth(120);
        ImGui::Combo("##season", &g_season_pick, kSeasons, 4);
        ImGui::SameLine();
        if (ImGui::Button("Set season")) g_season_req = true;
        ImGui::SetItemTooltip("Picks the season with the game's own routine: its temperature, and rain or snow\n"
                              "as the season brings them.");
        ImGui::EndDisabled();

        bool changed = ImGui::Checkbox("Set the weather myself", &g_hold);
        ImGui::SetItemTooltip("Holds temperature, rain and snowfall at these figures.\n"
                              "Off: the season's own weather comes back.");
        for (int i = 0; i < (int)(sizeof kPresets / sizeof kPresets[0]); ++i) {
            if (i) ImGui::SameLine();
            if (ImGui::Button(kPresets[i].name)) {
                g_temp = kPresets[i].temp; g_rain = kPresets[i].rain; g_snow = kPresets[i].snow;
                g_hold = true; changed = true;
            }
        }
        ImGui::BeginDisabled(!g_hold);
        ImGui::SetNextItemWidth(220);
        changed |= ImGui::SliderFloat("Temperature", &g_temp, -25.f, 40.f, "%.1f C");
        ImGui::SetNextItemWidth(220);
        changed |= ImGui::SliderFloat("Rain", &g_rain, 0.f, 30.f, "%.1f mm/h");
        ImGui::SetNextItemWidth(220);
        changed |= ImGui::SliderFloat("Snowfall", &g_snow, 0.f, 0.2f, "%.3f m/h");
        changed |= ImGui::Checkbox("Hold ground wetness", &g_hold_wet);
        ImGui::SetItemTooltip("Wet ground is muddy and slippery; 0 is bone dry, 1 soaked.");
        if (g_hold_wet) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(140);
            changed |= ImGui::SliderFloat("##wet", &g_wet, 0.f, 1.f, "%.2f");
        }
        ImGui::EndDisabled();
        if (changed) Save();
    }

    ImGui::SeparatorText("Time of day");
    if (!g_sun_ok) {
        ImGui::TextDisabled("Not available: this game version has a different sun (see the log).");
        return;
    }
    float shown = g_time_mode == 1 ? g_hour : g_time_mode == 2 ? CycleHour() : g_game_hour;
    if (std::isnan(shown)) ImGui::TextDisabled("Clock: --:--");
    else ImGui::Text("Clock: %02d:%02d", (int)shown, (int)((shown - (int)shown) * 60.f));
    const char* modes[] = { "The site's own", "Hold at an hour", "Day and night cycle" };
    int was = g_time_mode;
    ImGui::SetNextItemWidth(200);
    bool changed = ImGui::Combo("Time", &g_time_mode, modes, 3);
    if (changed && g_time_mode != 0 && was != g_time_mode) {
        // start from what is on screen, so the light does not jump
        g_hour = std::isnan(shown) ? 12.f : shown;
        g_cycle_from = GetTickCount64();
    }
    if (g_time_mode != 0) {
        float h = g_time_mode == 2 ? CycleHour() : g_hour;
        ImGui::SetNextItemWidth(220);
        if (ImGui::SliderFloat("Hour", &h, 0.f, 23.99f, "%.2f")) {
            g_hour = h; g_cycle_from = GetTickCount64(); changed = true;
        }
        const float quick[] = { 6.f, 9.f, 12.f, 17.f, 20.f, 0.f };
        const char* qn[] = { "Dawn", "Morning", "Noon", "Evening", "Dusk", "Night" };
        for (int i = 0; i < 6; ++i) {
            if (i) ImGui::SameLine();
            if (ImGui::SmallButton(qn[i])) { g_hour = quick[i]; g_cycle_from = GetTickCount64(); changed = true; }
        }
        if (g_time_mode == 2) {
            float base = CycleHour();
            ImGui::SetNextItemWidth(220);
            if (ImGui::SliderFloat("Day length", &g_day_minutes, 1.f, 240.f, "%.0f real minutes", ImGuiSliderFlags_Logarithmic)) {
                g_hour = base; g_cycle_from = GetTickCount64(); changed = true;
            }
        }
    }
    if (changed) Save();
}

// avatar.toml is read into state+0x13120 (dirttown.exe 0.1.0). Fields we use:
//   +0x0C walk.speed (m/s)   +0x10 walk.acceleration   +0x14 walk.run   +0x18 walk.sprint
// The walker movement code (0x1410F6A6D) does
//   vmovss xmm1, [rbx+RUN] ; vmaxss xmm0, xmm6, xmm1 ; ... ; vmulss xmm5, xmm4, [rbx+SPEED]
// We find the absolute state offsets from those instructions.
#include "speed.h"
#include "log.h"
#include "sig.h"
#include <windows.h>
#include <cmath>
#include <mutex>

namespace {

// run factor, then walk speed, in the walker's target-speed calculation
const char* kRunSpeedSig =
    "C5 FA 10 8B ?? ?? ?? ?? C5 CA 5F C1 C4 41 18 57 E4 C5 7A 10 9B ?? ?? ?? ?? "
    "C4 C1 78 2F E4 0F 86 ?? ?? ?? ?? C5 DA 59 AB ?? ?? ?? ??";
// walk speed, then acceleration
const char* kSpeedAccelSig =
    "C5 FA 10 8B ?? ?? ?? ?? C5 FA 10 05 ?? ?? ?? ?? C5 7A 5F E1 C5 BA 59 83 ?? ?? ?? ??";
// sprint factor (the branch taken when sprint is held)
const char* kSprintSig = "C5 FA 10 8B ?? ?? ?? ?? C5 CA 5F C1 E9";

uint32_t g_speed_off = 0, g_accel_off = 0, g_run_off = 0, g_sprint_off = 0;
bool g_found = false;
bool g_hooked = false;

std::mutex g_mutex; // guards everything below
float g_mult = 1.f;
bool g_scale_accel = true;
ULONGLONG g_last_tick_ms = 0;

// What the game wants (its own values) and what we last wrote.
struct Scaled {
    float base = 0.f, written = NAN;
    void Apply(float* field, float factor)
    {
        if (*field != written) base = *field; // the game (re)loaded it, or first tick
        written = base * factor;
        *field = written;
    }
};
Scaled g_speed, g_accel;
float g_run = 0.f, g_sprint = 0.f;

} // namespace

bool SpeedInit()
{
    auto rs = SigFindAll(kRunSpeedSig);
    auto sa = SigFindAll(kSpeedAccelSig);
    auto sp = SigFindAll(kSprintSig);
    if (rs.size() != 1 || sa.size() != 1 || sp.size() != 1) {
        Log("speed: signatures matched %zu/%zu/%zu times, need 1 each -- disabled", rs.size(), sa.size(), sp.size());
        return false;
    }
    g_run_off = SigU32(rs[0] + 4);
    g_speed_off = SigU32(rs[0] + 40);
    g_accel_off = SigU32(sa[0] + 24);
    g_sprint_off = SigU32(sp[0] + 4);
    // Sanity: both sites must read the same walk.speed, and the fields sit together.
    if (SigU32(sa[0] + 4) != g_speed_off || g_accel_off != g_speed_off + 4 || g_run_off != g_speed_off + 8 ||
        g_sprint_off != g_speed_off + 12) {
        Log("speed: offsets don't line up (speed 0x%X accel 0x%X run 0x%X sprint 0x%X) -- disabled", g_speed_off,
            g_accel_off, g_run_off, g_sprint_off);
        return false;
    }
    Log("speed: walk.speed at state+0x%X (accel +4, run +8, sprint +12)", g_speed_off);
    g_found = true;
    return true;
}

void SpeedSetHooked() { g_hooked = g_found; }

void SpeedOnTick(void* state)
{
    if (!g_found) return;
    auto* s = (uint8_t*)state;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_last_tick_ms = GetTickCount64();
    g_speed.Apply((float*)(s + g_speed_off), g_mult);
    g_accel.Apply((float*)(s + g_accel_off), g_scale_accel ? g_mult : 1.f);
    g_run = *(float*)(s + g_run_off);
    g_sprint = *(float*)(s + g_sprint_off);
}

SpeedStatus SpeedGetStatus()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    SpeedStatus st{};
    st.available = g_found && g_hooked;
    st.in_site = g_last_tick_ms && GetTickCount64() - g_last_tick_ms < 1500;
    st.base_walk = g_speed.base;
    st.run = g_run;
    st.sprint = g_sprint;
    st.multiplier = g_mult;
    st.scale_accel = g_scale_accel;
    return st;
}

void SpeedSetMultiplier(float m)
{
    if (!(m > 0.f)) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (m != g_mult) Log("speed: multiplier %.2f -> %.2f", g_mult, m);
    g_mult = m;
}

void SpeedSetScaleAccel(bool on)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_scale_accel = on;
}

// What we know about dirttown.exe 0.1.0 (build 32f1c090b71d), from reading its code:
//
//  * The simulation state object ("state" below) is passed as the first argument (rcx)
//    to the per-tick update function (0x1410E1050 in this build). That function ends
//    each tick with  add dword [state+0x164D8], 1   -- the tick counter.
//  * The balance is a double at [state+0x111E8]. Selling does
//        vaddsd xmm0, xmm0, [rbx+0x111E8]
//        vmovsd [rbx+0x111E8], xmm0
//        vmovsd xmm0, [rbx+0x111F8]      ; "total earned", also a double
//    and the shop compares a price against [state+0x111E8] before buying.
//
// We find both by byte signature so small game updates don't break the mod, and we
// only ever touch the state from inside the tick hook (the game's own thread).
#include "game.h"
#include "log.h"
#include "sig.h"
#include "teleport.h"
#include "speed.h"
#include "waypoints.h"
#include "shop.h"
#include "truckload.h"
#include "compact.h"
#include "weather.h"
#include "blast.h"
#include <windows.h>
#include <MinHook.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace {

// The per-tick update, found through its caller (the same bytes in builds 32f1c090b71d,
// 9b728dc85f75 and 0.2.0 5c25db8fe242 but for the stack slot, while the tick's own prologue changed):
//   mov rax,[rcx+8]; movzx edx, byte [rax+X]; mov [rsp+??],dl; call ..;
//   mov rcx,[rsi+8]; mov rdi,rax; call TICK  (rel32 at +28)
const char* kTickCallSig =
    "48 8B 41 08 0F B6 90 ?? ?? ?? ?? 88 54 24 ?? E8 ?? ?? ?? ?? 48 8B 4E 08 48 89 C7 E8 ?? ?? ?? ??";
// The tick itself starts with eight pushes and a frame, and early on reads the same byte as its
// caller: movzx eax, byte [rcx+X]
const char* kTickPrologueSig = "41 57 41 56 41 55 41 54 55 57 56 53 48 81 EC";
const char* kTickFlagSig = "0F B6 81 ?? ?? ?? ??";
// Near its end it counts the tick: add dword [rbx+X], 1 (or [r11+X], 41 83 83: the same bytes after 41)
const char* kTickCountSig = "83 83 ?? ?? ?? ?? 01";

// The sale: vaddsd xmm0,xmm0,[rbx+BAL] ; vmovsd [rbx+BAL],xmm0 ; vmovsd xmm0,[rbx+EARNED]
const char* kSaleSig =
    "C5 FB 58 83 ?? ?? ?? ?? C5 FB 11 83 ?? ?? ?? ?? C5 FB 10 83 ?? ?? ?? ??";

// ---- state shared between the tick thread and the menu ---------------------------

using TickFn = void (*)(void*, void*, void*, void*);
TickFn g_orig_tick = nullptr;

uint32_t g_balance_off = 0;
uint32_t g_earned_off = 0;
bool g_hooked = false;   // tick hook installed
bool g_money_ok = false; // balance offset found

std::mutex g_mutex;              // guards everything below
double g_pending_add = 0.0;
double g_pending_remove = 0.0;
bool g_pending_remove_floor = true;
bool g_pending_set = false;
double g_pending_set_value = 0.0;
double g_seen_balance = 0.0;
double g_seen_earned = 0.0;
int g_seen_tick = 0;
ULONGLONG g_last_tick_ms = 0;

uint32_t g_tick_off = 0; // the tick counter, only used for display (0: not found)

void HookedTick(void* state, void* a2, void* a3, void* a4)
{
    if (state && g_money_ok) {
        auto* s = (uint8_t*)state;
        auto* balance = (double*)(s + g_balance_off);
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_pending_set) {
            Log("set balance %.2f -> %.2f", *balance, g_pending_set_value);
            *balance = g_pending_set_value;
            g_pending_set = false;
        }
        if (g_pending_add != 0.0) {
            Log("add %.2f to balance %.2f", g_pending_add, *balance);
            *balance += g_pending_add;
            g_pending_add = 0.0;
        }
        if (g_pending_remove != 0.0) {
            double before = *balance;
            double after = before - g_pending_remove;
            if (g_pending_remove_floor && after < 0.0) after = before < 0.0 ? before : 0.0;
            Log("remove %.2f from balance %.2f -> %.2f", g_pending_remove, before, after);
            *balance = after;
            g_pending_remove = 0.0;
        }
        g_seen_balance = *balance;
        g_seen_earned = *(double*)(s + g_earned_off);
        g_seen_tick = g_tick_off ? *(int*)(s + g_tick_off) : 0;
        g_last_tick_ms = GetTickCount64();
    }
    if (state) {
        // Each has its own lock; all run before the game's tick, like the money edits.
        TeleportOnTick(state);
        WaypointsTick(state, TeleportGroundHeight());
        SpeedOnTick(state);
        ShopOnTick(state);
        WeatherOnTick(state);
        BlastOnTick(state);
        TruckLoadOnTick(state);
        CompactOnTick(state);
    }
    g_orig_tick(state, a2, a3, a4);
}

} // namespace

bool GameInit()
{
    auto sale = SigFindAll(kSaleSig);
    // The vaddsd and vmovsd must name the same offset.
    uint8_t* sale_hit = nullptr;
    for (auto* p : sale)
        if (memcmp(p + 4, p + 12, 4) == 0) { if (sale_hit) { sale_hit = nullptr; break; } sale_hit = p; }
    if (sale_hit) {
        g_balance_off = SigU32(sale_hit + 4);
        g_earned_off = SigU32(sale_hit + 20);
        g_money_ok = true;
        Log("balance at state+0x%X, earned at state+0x%X (found at exe+0x%llX)", g_balance_off, g_earned_off,
            SigRva(sale_hit));
    } else {
        Log("balance signature: %zu match(es), need exactly 1 -- game updated? money disabled", sale.size());
    }

    bool teleport_ok = TeleportInit();
    bool speed_ok = SpeedInit();
    if (!g_money_ok && !teleport_ok && !speed_ok) return false; // nothing would use the hook

    auto calls = SigFindAll(kTickCallSig);
    if (calls.size() != 1) {
        Log("tick signature: %zu match(es), need exactly 1 -- game updated? money, teleport and speed disabled",
            calls.size());
        return false;
    }
    uint8_t* tick = SigRel32(calls[0] + 28);
    auto flag = SigFindIn(kTickFlagSig, tick, tick + 0xA0);
    if (SigFindIn(kTickPrologueSig, tick, tick + 15).size() != 1 || flag.size() != 1 ||
        SigU32(flag[0] + 3) != SigU32(calls[0] + 7)) {
        Log("tick function at exe+0x%llX looks different -- money, teleport and speed disabled", SigRva(tick));
        return false;
    }
    auto count = SigFindIn(kTickCountSig, tick, tick + 0x1000);
    if (!count.empty()) g_tick_off = SigU32(count[0] + 2);
    Log("tick function at exe+0x%llX, tick counter at state+0x%X", SigRva(tick), g_tick_off);

    if (MH_CreateHook(tick, (void*)&HookedTick, (void**)&g_orig_tick) != MH_OK || MH_EnableHook(tick) != MH_OK) {
        Log("could not hook the tick function");
        return false;
    }
    g_hooked = true;
    TeleportSetHooked();
    SpeedSetHooked();
    Log("tick hooked");
    return true;
}

unsigned GameTickOffset() { return g_tick_off; }

GameStatus GameGetStatus()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    GameStatus st{};
    st.hooked = g_hooked && g_money_ok;
    st.in_site = g_last_tick_ms && GetTickCount64() - g_last_tick_ms < 1500;
    st.balance = g_seen_balance;
    st.earned = g_seen_earned;
    st.tick = g_seen_tick;
    return st;
}

void GameAddMoney(double amount)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_pending_add += amount;
}

void GameRemoveMoney(double amount, bool floor_at_zero)
{
    if (amount <= 0.0) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_pending_remove += amount;
    g_pending_remove_floor = floor_at_zero;
}

void GameSetMoney(double amount)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_pending_add = 0.0;
    g_pending_remove = 0.0;
    g_pending_set = true;
    g_pending_set_value = amount;
}

// How the game re-stands the walker (dirttown.exe 0.1.0, function at 0x140F3E930):
//
//   if (state->players->list not empty && OnFoot(state)) {             // 0x140C4C800
//                     (OnFoot: state->mode == 2 && walker->seat < 0)
//       Machine* m = state->machines[state->walker_base + state->local_player];
//       Walker*  w = FindWalker(state, m);                             // 0x140C4C5F0
//       ...x, z from w->pos (doubles at +0xE60)...
//       float y = GroundHeight(state, x, z);                           // 0x140C4FB90
//       double pos[4] = { x, y, z, z };
//       PlaceWalker(w, &state->physics, pos, w->height);               // 0x140428620
//       BumpMoveCounter(state, walker_base + local_player);            // 0x140E65F90
//   }
//
// We locate that function by signature, read the helper addresses and struct offsets
// out of its code, and repeat the same steps with our own x/z.
#include "teleport.h"
#include "log.h"
#include "sig.h"
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <mutex>

namespace {

// The re-stand function's prologue, its players-list check and the OnFoot call.
const char* kStandSig =
    "41 56 57 56 53 48 81 EC ?? ?? ?? ?? "
    "C5 F8 11 B4 24 ?? ?? ?? ?? C5 F8 11 BC 24 ?? ?? ?? ?? C5 78 11 84 24 ?? ?? ?? ?? "
    "C5 78 11 8C 24 ?? ?? ?? ?? C5 78 11 94 24 ?? ?? ?? ?? C5 78 11 9C 24 ?? ?? ?? ?? "
    "48 8B 81 ?? ?? ?? ?? 48 8D B4 24 ?? ?? ?? ?? 48 89 CB 48 8B 48 30 48 83 E6 E0 48 39 48 10 "
    "74 ?? 48 89 D9 E8 ?? ?? ?? ?? 84 C0 75";
// machines vector, local player index, walker base, FindWalker
const char* kFindWalkerSig =
    "48 8B 83 ?? ?? ?? ?? 4C 8B 83 ?? ?? ?? ?? 48 63 93 ?? ?? ?? ?? 48 03 93 ?? ?? ?? ?? "
    "49 29 C0 49 C1 F8 03 4C 39 C2 0F 83 ?? ?? ?? ?? 48 8B 04 D0 48 85 C0 0F 84 ?? ?? ?? ?? "
    "48 89 C2 48 89 D9 E8 ?? ?? ?? ??";
// physics system offset and walker position offset
const char* kPosSig =
    "0F B6 83 ?? ?? ?? ?? 4C 8D B3 ?? ?? ?? ?? C5 D8 59 E0 C4 E2 71 BC E5 C4 E3 79 04 DC 09 "
    "C4 E3 79 04 E4 52 C5 D8 59 E0 C4 E2 59 9C EB C4 C1 7D 10 A2 ?? ?? ?? ??";
// GroundHeight call
const char* kHeightSig =
    "C5 F8 10 CD C5 F8 10 D4 48 89 D9 88 44 24 ?? 4C 89 54 24 ?? "
    "C5 FA 11 64 24 ?? C5 FA 11 6C 24 ?? E8 ?? ?? ?? ??";
// walker height argument
const char* kHeightArgSig = "C4 C1 7A 10 9A ?? ?? ?? ?? C5 D8 16 E2 4C 89 D1";
// PlaceWalker and BumpMoveCounter calls
const char* kPlaceSig =
    "C5 F8 77 E8 ?? ?? ?? ?? 48 63 93 ?? ?? ?? ?? 48 89 D9 48 03 93 ?? ?? ?? ?? E8 ?? ?? ?? ??";
// Start of GroundHeight: the map rectangle (ints) and the cell size (float)
const char* kBoundsSig =
    "C5 E0 57 DB 44 8B 81 ?? ?? ?? ?? C5 FA 10 A1 ?? ?? ?? ?? 44 8B 89 ?? ?? ?? ?? "
    "8B 91 ?? ?? ?? ?? C4 C1 62 2A C0 44 8B 91 ?? ?? ?? ??";

// Start of OnFoot: cmp dword [rcx+MODE], 2
const char* kOnFootModeSig = "48 83 EC 38 49 89 CA 83 B9 ?? ?? ?? ?? 02 74";
// End of OnFoot: mov eax, [rax+SEAT] ; shr eax, 31  (seat < 0 means on foot)
const char* kOnFootSeatSig = "8B 80 ?? ?? ?? ?? C1 E8 1F 48 83 C4 38 C3";

using FindWalkerFn = void* (*)(void* state, void* machine);
using GroundHeightFn = float (*)(void* state, float x, float z);
using PlaceWalkerFn = void (*)(void* walker, void* physics, const double* pos, float height);
using BumpFn = void (*)(void* state, long long index);

struct Game {
    FindWalkerFn find_walker;
    GroundHeightFn ground_height;
    PlaceWalkerFn place_walker;
    BumpFn bump;
    uint32_t mode, seat; // play mode (2 = playing) and the walker's seat (negative = on foot)
    uint32_t players, machines, local_player, walker_base, physics, pos, height;
    uint32_t map_x, map_z, map_w, map_h, cell;
} G{};

bool g_found = false;
bool g_hooked = false;

std::mutex g_mutex; // guards everything below
bool g_pending = false;
double g_target_x = 0, g_target_z = 0;
bool g_on_foot = false;
double g_x = 0, g_y = 0, g_z = 0;
float g_bounds[4] = {};
ULONGLONG g_last_tick_ms = 0;
std::string g_last;

template <class... A> std::string Fmt(const char* f, A... a)
{
    char buf[256];
    snprintf(buf, sizeof buf, f, a...);
    return buf;
}

uint8_t* One(const char* what, std::vector<uint8_t*> hits)
{
    if (hits.size() == 1) return hits[0];
    Log("teleport: %s signature: %zu match(es), need exactly 1", what, hits.size());
    return nullptr;
}

uint8_t* At(void* state, uint32_t off) { return (uint8_t*)state + off; }

// The local player's walker, or null if there is none right now.
// The game's own OnFoot check traps (ud2) on one inconsistent state, so we don't call it
// every tick; we read the same fields it reads, with null checks.
void* LocalWalker(void* state, long long* index_out)
{
    uint8_t* players = *(uint8_t**)At(state, G.players);
    if (!players || *(void**)(players + 0x10) == *(void**)(players + 0x30)) return nullptr;

    auto* begin = *(void***)At(state, G.machines);
    auto* end = *(void***)At(state, G.machines + 8);
    long long idx = (long long)*(int*)At(state, G.local_player) + *(long long*)At(state, G.walker_base);
    if (idx < 0 || idx >= end - begin || !begin[idx]) return nullptr;
    if (index_out) *index_out = idx;
    return G.find_walker(state, begin[idx]);
}

bool OnFoot(void* state, void* walker)
{
    return walker && *(int*)At(state, G.mode) == 2 && *(int*)((uint8_t*)walker + G.seat) < 0;
}

void Bounds(void* state, float out[4])
{
    float cell = *(float*)At(state, G.cell);
    int x = *(int*)At(state, G.map_x), z = *(int*)At(state, G.map_z);
    int w = *(int*)At(state, G.map_w), h = *(int*)At(state, G.map_h);
    out[0] = x * cell;
    out[1] = z * cell;
    out[2] = (x + w) * cell;
    out[3] = (z + h) * cell;
}

} // namespace

bool TeleportInit()
{
    uint8_t* stand = One("re-stand", SigFindAll(kStandSig));
    if (!stand) return false;
    uint8_t* end = stand + 0x1000; // everything below lives inside that one function
    uint8_t* fw = One("find-walker", SigFindIn(kFindWalkerSig, stand, end));
    uint8_t* pos = One("position", SigFindIn(kPosSig, stand, end));
    uint8_t* hgt = One("height", SigFindIn(kHeightSig, stand, end));
    uint8_t* harg = One("height-arg", SigFindIn(kHeightArgSig, stand, end));
    uint8_t* place = One("place", SigFindIn(kPlaceSig, stand, end));
    if (!fw || !pos || !hgt || !harg || !place) return false;

    G.players = SigU32(stand + 69);
    uint8_t* of = SigRel32(stand + 102); // OnFoot
    uint8_t* of_mode = One("on-foot mode", SigFindIn(kOnFootModeSig, of, of + 32));
    uint8_t* of_seat = One("on-foot seat", SigFindIn(kOnFootSeatSig, of, of + 0x160));
    if (!of_mode || !of_seat) return false;
    G.mode = SigU32(of_mode + 9);
    G.seat = SigU32(of_seat + 2);
    G.machines = SigU32(fw + 3);
    G.local_player = SigU32(fw + 17);
    G.walker_base = SigU32(fw + 24);
    G.find_walker = (FindWalkerFn)SigRel32(fw + 64);
    G.physics = SigU32(pos + 10);
    G.pos = SigU32(pos + 49);
    G.ground_height = (GroundHeightFn)SigRel32(hgt + 33);
    G.height = SigU32(harg + 5);
    G.place_walker = (PlaceWalkerFn)SigRel32(place + 4);
    G.bump = (BumpFn)SigRel32(place + 26);

    // Cross-checks: the place call must index the same player slot we read.
    if (SigU32(place + 11) != G.local_player || SigU32(place + 21) != G.walker_base) {
        Log("teleport: player slot offsets disagree; disabled");
        return false;
    }
    uint8_t* gh = (uint8_t*)G.ground_height;
    if (SigFindIn(kBoundsSig, gh, gh + 64).size() != 1 || gh != SigFindIn(kBoundsSig, gh, gh + 64)[0]) {
        Log("teleport: ground-height function looks different; disabled");
        return false;
    }
    G.map_x = SigU32(gh + 7);
    G.cell = SigU32(gh + 15);
    G.map_z = SigU32(gh + 22);
    G.map_w = SigU32(gh + 28);
    G.map_h = SigU32(gh + 40);

    Log("teleport: re-stand at exe+0x%llX, place exe+0x%llX, height exe+0x%llX; walker pos +0x%X, "
        "local player +0x%X, mode +0x%X, seat +0x%X, map +0x%X/+0x%X/+0x%X/+0x%X cell +0x%X",
        SigRva(stand), SigRva((void*)G.place_walker), SigRva((void*)G.ground_height), G.pos, G.local_player,
        G.mode, G.seat, G.map_x, G.map_z, G.map_w, G.map_h, G.cell);
    g_found = true;
    return true;
}

void TeleportSetHooked() { g_hooked = g_found; }

void TeleportOnTick(void* state)
{
    if (!g_found) return;
    long long idx = 0;
    void* w = LocalWalker(state, &idx);

    std::lock_guard<std::mutex> lock(g_mutex);
    g_last_tick_ms = GetTickCount64();
    Bounds(state, g_bounds);
    g_on_foot = OnFoot(state, w);
    if (g_on_foot) {
        const double* p = (const double*)((uint8_t*)w + G.pos);
        g_x = p[0];
        g_y = p[1];
        g_z = p[2];
    }
    if (!g_pending) return;
    g_pending = false;

    double x = g_target_x, z = g_target_z;
    if (!g_on_foot) {
        g_last = "Not teleported: you need to be on foot.";
        Log("teleport: refused, not on foot");
        return;
    }
    if (!std::isfinite(x) || !std::isfinite(z) || x < g_bounds[0] || z < g_bounds[1] || x >= g_bounds[2] ||
        z >= g_bounds[3]) {
        g_last = Fmt("Not teleported: (%.1f, %.1f) is off the map.", x, z);
        Log("teleport: refused, (%.2f, %.2f) off the map", x, z);
        return;
    }
    float y = G.ground_height(state, (float)x, (float)z);
    alignas(32) double target[4] = { x, (double)y, z, z };
    float height = *(float*)((uint8_t*)w + G.height);
    Log("teleport: from (%.2f, %.2f, %.2f) to (%.2f, %.2f, %.2f)", g_x, g_y, g_z, x, (double)y, z);
    G.place_walker(w, At(state, G.physics), target, height);
    G.bump(state, idx);
    g_last = Fmt("Teleported to (%.1f, %.1f, %.1f).", x, (double)y, z);
}

TeleportStatus TeleportGetStatus()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    TeleportStatus st{};
    st.available = g_found && g_hooked;
    st.in_site = g_last_tick_ms && GetTickCount64() - g_last_tick_ms < 1500;
    st.on_foot = g_on_foot;
    st.x = g_x;
    st.y = g_y;
    st.z = g_z;
    st.map_x0 = g_bounds[0];
    st.map_z0 = g_bounds[1];
    st.map_x1 = g_bounds[2];
    st.map_z1 = g_bounds[3];
    st.last = g_last;
    return st;
}

void TeleportTo(double x, double z)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_pending = true;
    g_target_x = x;
    g_target_z = z;
}

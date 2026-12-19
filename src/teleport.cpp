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
//
// Teleport to a machine: the game respawns a machine beside another with
//   bool FindSpotBeside(State*, Machine* target, const float extents[4],
//                       float* x, float* z, float* yaw);                // 0x140C7DC80
// which searches a ring round the target for a clear spot. We ask it for a spot the
// size of a person, then teleport there as above.
//
// FindSpotBeside only works on vehicles: it reads fields (+0xDA0, +0x10B0) that other
// entries of state->machines don't have (passing those crashed the game). The game
// keeps two lists of vehicle objects, each a pointer to a std::vector<Vehicle*>:
//   *(state+0x119C8)  drivable vehicles: the enter code (0x140CD2412) asks
//                     "is this machine in the list?" (0x140C37870) before seating you
//   *(state+0x118B8)  stations (forward station, crusher...): searched when the game
//                     respawns you beside the forward station (0x140C7D760)
// We list those plus the general machines list (state->machines), where the dozer and
// the trucks are. A vehicle's name is the std::string at +0x08. Its position comes
// from the virtual getter every machine has (vtable+0xB0, called as fn(double out[4], m)).
//
// FindSpotBeside is only ever called by the game on stations: drivable vehicles (the
// dirt bike, for one) lack the model data it reads, and passing one crashed the game.
// So stations get the game's clear-spot search; a drivable vehicle gets a spot a set
// distance from it, on the side facing the player.
#include "teleport.h"
#include "log.h"
#include "minimap.h"
#include "sig.h"
#include <windows.h>
#include <algorithm>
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
// (registers vary between builds: x +7, cell +15, z +22, w +28, h +40)
const char* kBoundsSig =
    "C5 ?? 57 ?? 44 8B 81 ?? ?? ?? ?? C5 FA 10 ?? ?? ?? ?? ?? 44 8B ?? ?? ?? ?? ?? "
    "8B 91 ?? ?? ?? ?? C4 C1 ?? 2A C0 44 8B ?? ?? ?? ?? ??";

// Start of OnFoot: cmp dword [rcx+MODE], 2
const char* kOnFootModeSig = "48 83 EC 38 49 89 CA 83 B9 ?? ?? ?? ?? 02 74";
// End of OnFoot: mov eax, [rax+SEAT] ; shr eax, 31  (seat < 0 means on foot)
const char* kOnFootSeatSig = "8B 80 ?? ?? ?? ?? C1 E8 1F 48 83 C4 38 C3";
// Inside OnFoot: mov eax, [rcx+CONTROLLED] ; test eax, eax ; js  -- the index in
// state->machines of the machine the local player controls (the walker, or a vehicle)
const char* kControlledSig = "8B 81 ?? ?? ?? ?? 85 C0 78";

// FindSpotBeside's prologue, up to its use of the target machine and the out pointers
const char* kSpotSig =
    "57 56 53 48 81 EC ?? ?? ?? ?? C5 F8 11 B4 24 ?? ?? ?? ?? C5 F8 11 BC 24 ?? ?? ?? ?? "
    "C5 78 11 84 24 ?? ?? ?? ?? C5 FA 10 0D ?? ?? ?? ?? 48 63 82 ?? ?? ?? ?? 48 69 C0 ?? ?? ?? ?? "
    "48 89 CE 48 8B 8A ?? ?? ?? ?? 4C 89 C3 4C 89 CF";
// ...inside it: vaddpd ymm3, ymm3, [rdx+POS]  (the target machine's position)
const char* kMachinePosSig = "C5 E5 58 9A ?? ?? ?? ??";
// The enter code: mov rcx, [rbx+DRIVABLE]; ... call IsInList(list, machine); test rax, rax
const char* kDrivableListSig =
    "48 8B 8B ?? ?? ?? ?? 4C 89 4C 24 ?? 4C 89 54 24 ?? 48 89 54 24 ?? E8 ?? ?? ?? ?? "
    "4C 8B 4C 24 ?? 4C 8B 54 24 ?? 48 85 C0";
// 0.2.0 (5c25db8fe242): the same enter code, with the state in r9 and four values kept:
//   mov rcx,[r9+DRIVABLE]; mov [rsp+..],r10; mov [rsp+..],r9; mov [rsp+..],r11; mov [rsp+..],rdx; call IsInList
const char* kDrivableListSig2 =
    "49 8B 89 ?? ?? ?? ?? 4C 89 54 24 ?? 4C 89 4C 24 ?? 4C 89 5C 24 ?? 48 89 54 24 ?? E8 ?? ?? ?? ?? "
    "4C 8B 4C 24 ?? 4C 8B 54 24 ?? 48 85 C0";
// The respawn code reading a machine's position: mov r8,[rax]; lea rcx,[r15+0x20];
// mov rdx,rax; call [r8+SLOT]   (SLOT at +13 in both versions)
const char* kMachineGetPosSig =
    "4C 8B 00 49 8D 4F 20 48 89 C2 41 FF 90 ?? ?? ?? ?? C4 C1 7E 6F 47 20 48 8D 94 24 ?? ?? ?? ?? 4D 89 E8 4C 89 E1";
// 0.2.0: the same with rdi for r15 (and the last two registers vary between builds)
const char* kMachineGetPosSig2 =
    "4C 8B 00 48 8D 4F 20 48 89 C2 41 FF 90 ?? ?? ?? ?? C5 FE 6F 47 20 48 8D 54 24 ?? 4D 89 ?? ?? 89 ??";
// IsInList's start: list begin/end, then the machine kept in rsi
const char* kIsInListSig = "57 56 53 4C 8B 01 4C 8B 49 08 4D 29 C1 49 C1 F9 03 48 89 D6";
// The forward-station finder loading the station list: mov rax, [rcx+STATIONS]; begin; end
const char* kVehicleListSig =
    "48 8B 81 ?? ?? ?? ?? 4C 8B 08 4C 8B 50 08 4D 29 CA 49 89 CB 48 89 D7 4C 89 C3 49 C1 FA 03";

using FindSpotFn = bool (*)(void* state, void* machine, const float* extents, float* x, float* z, float* yaw);
using FindWalkerFn = void* (*)(void* state, void* machine);
using PlaceWalkerFn = void (*)(void* walker, void* physics, const double* pos, float height);
using BumpFn = void (*)(void* state, long long index);

struct Game {
    FindWalkerFn find_walker;
    GroundHeightFn ground_height;
    PlaceWalkerFn place_walker;
    BumpFn bump;
    FindSpotFn find_spot;  // null if not found: machine teleport disabled
    uint32_t machine_pos;  // (found to confirm the spot finder; positions come from the getter)
    uint32_t vehicles;     // state offset of the pointer to the station list
    uint32_t drivable;     // state offset of the pointer to the drivable-vehicle list
    uint32_t get_pos_slot; // vtable byte offset of a machine's position getter
    uint32_t controlled;   // state offset of the controlled machine's index (0 if not found)
    uint32_t mode, seat; // play mode (2 = playing) and the walker's seat (negative = on foot)
    uint32_t players, machines, local_player, walker_base, physics, pos, height;
    uint32_t map_x, map_z, map_w, map_h, cell;
} G{};

bool g_found = false;
bool g_hooked = false;

std::mutex g_mutex; // guards everything below
bool g_pending = false;
double g_target_x = 0, g_target_z = 0;
bool g_pending_machine = false;
uintptr_t g_target_id = 0;
std::string g_target_name;
// Where the local player is for the mini-map: the controlled machine (walker or vehicle).
bool g_you_valid = false;
double g_you_x = 0, g_you_z = 0, g_head_x = 0, g_head_z = 0;
float g_heading = 0;
bool g_heading_valid = false;
uintptr_t g_you_id = 0;
float g_machine_dist = 4.0f; // m from a drivable vehicle's centre
std::vector<TeleportMachine> g_machines;
int g_machine_scan = 0;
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

std::string MachineName(void* m)
{
    // libstdc++ std::string: data pointer, then length
    const char* p = *(const char**)((uint8_t*)m + 8);
    size_t n = *(size_t*)((uint8_t*)m + 16);
    if (!p || n == 0 || n > 128) return "(unnamed)";
    return std::string(p, n);
}

// A list of vehicles: begin/end of the std::vector<Vehicle*> at *(state+off), or false.
bool VehicleList(void* state, uint32_t off, void**& begin, void**& end)
{
    auto* vec = *(void***)At(state, off); // points at the vector's begin/end/cap
    if (!vec) return false;
    begin = (void**)vec[0];
    end = (void**)vec[1];
    return begin && end >= begin && end - begin < 100000;
}

// Every machine on the site, once each: the general machines list (dozer, trucks...,
// and players, filtered out later) plus the two vehicle lists (stations live only there).
// Only the virtual position getter and the name at +0x08 are read from these.
std::vector<void*> AllVehicles(void* state)
{
    std::vector<void*> out;
    auto* mb = *(void***)At(state, G.machines);
    auto* me = *(void***)At(state, G.machines + 8);
    if (mb && me >= mb && me - mb < 100000)
        for (void** p = mb; p < me; ++p)
            if (*p) out.push_back(*p);
    for (uint32_t off : { G.drivable, G.vehicles }) {
        void **begin, **end;
        if (!VehicleList(state, off, begin, end)) continue;
        for (void** p = begin; p < end; ++p)
            if (*p && std::find(out.begin(), out.end(), *p) == out.end()) out.push_back(*p);
    }
    return out;
}

// A machine's position through its virtual getter (safe for every machine type).
bool MachinePos(void* m, double& x, double& z)
{
    using GetPosFn = void (*)(double* out, void* m);
    void** vtable = *(void***)m;
    if (!vtable) return false;
    alignas(32) double out[8] = {};
    ((GetPosFn)vtable[G.get_pos_slot / 8])(out, m);
    x = out[0];
    z = out[2];
    return std::isfinite(x) && std::isfinite(z);
}

bool IsStation(void* state, void* m)
{
    void **begin, **end;
    if (!VehicleList(state, G.vehicles, begin, end)) return false;
    return std::find(begin, end, m) != end;
}

// Every vehicle on the site. Game thread.
void ScanMachines(void* state, std::vector<TeleportMachine>& out)
{
    out.clear();
    for (void* m : AllVehicles(state)) {
        if (G.find_walker(state, m)) continue; // never list players
        double x, z;
        if (!MachinePos(m, x, z)) continue;
        out.push_back({ (uintptr_t)m, MachineName(m), x, z, IsStation(state, m) });
    }
}

// Track the local player's position (whatever they control) and heading for the mini-map.
void UpdateYou(void* state, void* walker)
{
    double x = 0, z = 0;
    bool ok = false;
    g_you_id = 0;
    if (G.controlled && G.get_pos_slot) {
        auto* begin = *(void***)At(state, G.machines);
        auto* end = *(void***)At(state, G.machines + 8);
        long long i = *(int*)At(state, G.controlled);
        if (begin && i >= 0 && i < end - begin && begin[i] && MachinePos(begin[i], x, z)) {
            ok = true;
            g_you_id = (uintptr_t)begin[i];
        }
    }
    if (!ok && walker && OnFoot(state, walker)) { // fallback: the walker's own position
        const double* p = (const double*)((uint8_t*)walker + G.pos);
        x = p[0], z = p[2], ok = std::isfinite(x) && std::isfinite(z);
    }
    if (!ok) { g_you_valid = false; return; }
    if (!g_you_valid || std::hypot(x - g_head_x, z - g_head_z) > 20.0) { // fresh start or a teleport
        g_head_x = x, g_head_z = z;
        g_heading_valid = false;
    } else if (std::hypot(x - g_head_x, z - g_head_z) > 0.3) { // moved enough to tell a direction
        g_heading = (float)std::atan2(z - g_head_z, x - g_head_x);
        g_heading_valid = true;
        g_head_x = x, g_head_z = z;
    }
    g_you_x = x, g_you_z = z;
    g_you_valid = true;
}

// Put the local walker at (x, z) on the ground. Caller holds g_mutex and has checked on foot.
void Place(void* state, void* w, long long idx, double x, double z, const std::string& what)
{
    if (!std::isfinite(x) || !std::isfinite(z) || x < g_bounds[0] || z < g_bounds[1] || x >= g_bounds[2] ||
        z >= g_bounds[3]) {
        g_last = Fmt("Not teleported: (%.1f, %.1f) is off the map.", x, z);
        Log("teleport: refused, (%.2f, %.2f) off the map", x, z);
        return;
    }
    float y = G.ground_height(state, (float)x, (float)z);
    alignas(32) double target[4] = { x, (double)y, z, z };
    float height = *(float*)((uint8_t*)w + G.height);
    Log("teleport: from (%.2f, %.2f, %.2f) to (%.2f, %.2f, %.2f)%s%s", g_x, g_y, g_z, x, (double)y, z,
        what.empty() ? "" : ", beside ", what.c_str());
    G.place_walker(w, At(state, G.physics), target, height);
    G.bump(state, idx);
    g_last = what.empty() ? Fmt("Teleported to (%.1f, %.1f, %.1f).", x, (double)y, z)
                          : "Teleported beside " + what + ".";
}

void PlaceBesideMachine(void* state, void* w, long long idx)
{
    // The list the menu showed can be a moment old: the vehicle must still be in one of
    // the game's vehicle lists, under the same name.
    void* m = nullptr;
    for (void* v : AllVehicles(state))
        if ((uintptr_t)v == g_target_id) { m = v; break; }
    if (!m || G.find_walker(state, m) || MachineName(m) != g_target_name) {
        g_last = "Not teleported: " + g_target_name + " is no longer on the site.";
        Log("teleport: vehicle '%s' gone", g_target_name.c_str());
        return;
    }
    if (!IsStation(state, m)) {
        // Drivable vehicle: a set distance away, on the side facing the player.
        double mx, mz;
        if (!MachinePos(m, mx, mz)) {
            g_last = "Not teleported: could not read where " + g_target_name + " is.";
            return;
        }
        double dx = g_x - mx, dz = g_z - mz, len = std::sqrt(dx * dx + dz * dz);
        if (!(len > 0.1)) dx = 1, dz = 0, len = 1;
        Place(state, w, idx, mx + dx / len * g_machine_dist, mz + dz / len * g_machine_dist, g_target_name);
        return;
    }
    // Station: the game's own clear-spot search.
    const float person[4] = { 0.5f, 0.5f, 0.5f, 0.5f }; // half-size of someone on foot, m
    float x = 0, z = 0, yaw = 0;
    if (!G.find_spot(state, m, person, &x, &z, &yaw)) {
        g_last = "Not teleported: no clear spot found beside " + g_target_name + ".";
        Log("teleport: no clear spot beside '%s'", g_target_name.c_str());
        return;
    }
    Place(state, w, idx, x, z, g_target_name);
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
    if (uint8_t* c = One("controlled machine", SigFindIn(kControlledSig, of, of + 48))) G.controlled = SigU32(c + 2);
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
    // Teleport to a machine (optional: plain teleport works without it).
    uint8_t* spot = One("find-spot", SigFindAll(kSpotSig));
    uint8_t* mp = spot ? One("machine-pos", SigFindIn(kMachinePosSig, spot, spot + 0x100)) : nullptr;
    uint8_t* vl = One("station-list", SigFindAll(kVehicleListSig));
    // Each pattern: where the list's offset and the IsInList call's rel32 are in it.
    uint8_t* dl = nullptr;
    int dl_call = 0;
    {
        auto a = SigFindAll(kDrivableListSig), b = SigFindAll(kDrivableListSig2);
        if (a.size() == 1 && b.empty()) { dl = a[0]; dl_call = 23; }
        else if (b.size() == 1 && a.empty()) { dl = b[0]; dl_call = 28; }
        else Log("teleport: drivable-list signature: %zu/%zu match(es), need exactly 1", a.size(), b.size());
    }
    uint8_t* gp = nullptr;
    {
        auto a = SigFindAll(kMachineGetPosSig), b = SigFindAll(kMachineGetPosSig2);
        if (a.size() + b.size() == 1) gp = a.empty() ? b[0] : a[0];
        else Log("teleport: machine-get-pos signature: %zu/%zu match(es), need exactly 1", a.size(), b.size());
    }
    // The drivable list's lookup must really be "is this machine in the list".
    if (dl && SigFindIn(kIsInListSig, SigRel32(dl + dl_call), SigRel32(dl + dl_call) + 20).empty()) {
        Log("teleport: drivable-list lookup looks different");
        dl = nullptr;
    }
    if (gp && (SigU32(gp + 13) % 8 != 0 || SigU32(gp + 13) > 0x1000)) {
        Log("teleport: machine position getter slot looks wrong");
        gp = nullptr;
    }
    if (spot && mp && vl && dl && gp) {
        G.get_pos_slot = SigU32(gp + 13);
        G.find_spot = (FindSpotFn)spot;
        G.machine_pos = SigU32(mp + 4);
        G.vehicles = SigU32(vl + 3);
        G.drivable = SigU32(dl + 3);
        Log("teleport: vehicles: drivable list state+0x%X, station list state+0x%X, find-spot exe+0x%llX, "
            "position getter vtable+0x%X",
            G.drivable, G.vehicles, SigRva(spot), G.get_pos_slot);
    }
    if (!G.find_spot) Log("teleport: teleport to machine disabled");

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
    if (G.find_spot && (g_machine_scan++ % 15 == 0 || g_pending_machine)) ScanMachines(state, g_machines);
    UpdateYou(state, w);
    MinimapTick(state, G.ground_height, g_bounds);

    if (!g_pending && !g_pending_machine) return;
    bool to_machine = g_pending_machine;
    g_pending = g_pending_machine = false;

    if (!g_on_foot) {
        g_last = "Not teleported: you need to be on foot.";
        Log("teleport: refused, not on foot");
        return;
    }
    if (to_machine)
        PlaceBesideMachine(state, w, idx);
    else
        Place(state, w, idx, g_target_x, g_target_z, "");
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
    st.machines_available = G.find_spot != nullptr;
    st.machine_distance = g_machine_dist;
    st.machines = g_machines;
    st.you_valid = g_you_valid;
    st.you_x = g_you_x;
    st.you_z = g_you_z;
    st.you_id = g_you_id;
    st.heading = g_heading;
    st.heading_valid = g_heading_valid;
    return st;
}

GroundHeightFn TeleportGroundHeight() { return g_found ? G.ground_height : nullptr; }

void TeleportTo(double x, double z)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_pending = true;
    g_pending_machine = false;
    g_target_x = x;
    g_target_z = z;
}

void TeleportSetMachineDistance(float metres)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_machine_dist = std::clamp(metres, 1.0f, 30.0f);
}

void TeleportToMachine(uintptr_t id, const std::string& name)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_pending_machine = true;
    g_pending = false;
    g_target_id = id;
    g_target_name = name;
}

void* TeleportDrivenVehicle(void* state, std::string* name)
{
    if (!g_found || !G.controlled || !state) return nullptr;
    auto* begin = *(void***)At(state, G.machines);
    auto* end = *(void***)At(state, G.machines + 8);
    long long i = *(int*)At(state, G.controlled);
    if (!begin || end < begin || i < 0 || i >= end - begin || !begin[i]) return nullptr;
    void* m = begin[i];
    if (G.find_walker(state, m)) return nullptr; // on foot: the walker is what is controlled
    if (name) *name = MachineName(m);
    return m;
}

unsigned TeleportMachinesOffset() { return g_found ? G.machines : 0; }

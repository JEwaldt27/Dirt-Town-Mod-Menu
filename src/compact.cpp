// The roller packs to 100% in one pass (game build 0.2.0 25c710534b58).
//
// The roller's panel ("GROUND gravel 100%  done") reads the ground under the drum with
//   READ(Reading* out, State*, Machine*)            (0x1410F3010)
// which walks the cells the drum covers and, for each, finds its column of layers with
//   LOOKUP(int out[3], Grid* (state+0x3990), uint32 cell, float y)   (0x1408B0E90)
// out = { cell, slot (negative: none), index in block }, and the cell's 32-byte record is
//   block = (cell / W >> 5) * BLOCKS_PER_ROW + ((cell % W) >> 5)      W at state+0x3A44, +0x3A4C
//   rec   = POOL + ((TABLE[block].slots[slot] << 10) + index) * 32    TABLE state+0x3BA0, POOL +0x3BD8
// rec+0x08 holds the top's packing in its low 16 bits (0 loose .. 65535), rec+0x0C four material
// numbers a byte each (5 bits), rec+0x10..0x1C the four layers' thickness. The panel shows
// packing / the material's cap (row +0x12C of the materials list at state+0x31D8) as its percent.
//
// So while this is on, each tick the mod calls READ for the roller you drive, catches every cell it
// looks up (LOOKUP for a stacked cell, COLUMN(grid, cell) for a plain one, which is most ground), and
// raises each cell's packing to the cap of the material READ reports: 100% on the panel.
#include "compact.h"
#include "log.h"
#include "sig.h"
#include "teleport.h"
#include "imgui.h"
#include <windows.h>
#include <MinHook.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

// The panel: mov rax, [rbx+0x178]; mov r8, [rax]; lea rcx, [rsp+..]; call READ
const char* kPanelReadSig = "48 8B 83 78 01 00 00 4C 8B 00 48 8D 8C 24 ?? ?? ?? ?? E8";
const char* kReadPrologue = "41 57 41 56 41 55 41 54 55 57 56 53 48 81 EC";
// Inside READ: the lookup and the record address after it
const char* kLookupSig =
    "49 8D 95 ?? ?? ?? ?? 44 8D 04 18 E8 ?? ?? ?? ?? 8B 4C 24 ?? 8B 44 24 ?? 85 C9 0F 88 ?? ?? ?? ?? "
    "31 D2 41 F7 B5 ?? ?? ?? ?? C1 E8 05 41 0F AF 85 ?? ?? ?? ?? C1 EA 05 01 D0 49 8B 95 ?? ?? ?? ?? "
    "89 C0 48 8D 04 40 48 8D 04 C2 48 8B 00 8B 14 88 8B 44 24 ?? 48 C1 E2 0A 48 01 C2 48 C1 E2 05 49 03 95";
constexpr size_t kLookupSigLen = 98;
// Inside READ, for a cell with no stack (slot negative): mov edx, eax; lea rcx, [r13+GRID]; call COLUMN;
// mov rdx, rax; jmp -- COLUMN(grid, cell) returns the cell's record. Most of the ground is like this.
const char* kColumnSig = "89 C2 49 8D 8D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 89 C2 E9";
// The panel's percent: mov r15, [rax+MATERIALS]; vmovss xmm10, [rax+..]; add r15, rdi; vmovss xmm6, [r15+CAP]
const char* kCapSig = "4C 8B B8 ?? ?? ?? ?? C5 7A 10 90 ?? ?? ?? ?? 49 01 FF C4 C1 7A 10 B7 ?? ?? ?? ??";
constexpr size_t kMaterialRow = 0x170;

using ReadFn = void (*)(void* out, void* state, void* machine);
using LookupFn = void* (*)(int* out, void* grid, uint32_t cell, float y);
using ColumnFn = uint8_t* (*)(void* grid, uint32_t cell);
ColumnFn g_column = nullptr;
ReadFn g_read = nullptr;
LookupFn g_orig_lookup = nullptr;
uint32_t g_width = 0, g_blocks_per_row = 0, g_table = 0, g_pool = 0, g_materials = 0, g_cap = 0;
bool g_ok = false;

// Set only on the game thread while the mod's own READ runs, so the hook ignores the panel's.
thread_local std::vector<uint8_t*>* t_cells = nullptr;
thread_local uint8_t* t_state = nullptr;

// Catches each cell the mod's own READ looks up, as its record.
void* HookedLookup(int* out, void* grid, uint32_t cell, float y)
{
    void* r = g_orig_lookup(out, grid, cell, y);
    if (!t_cells || !out || t_cells->size() >= 4096) return r;
    if (out[1] < 0) { // a plain column
        if (uint8_t* rec = g_column(grid, (uint32_t)out[0])) t_cells->push_back(rec);
        return r;
    }
    uint8_t* s = t_state; // a stacked cell: through its block's slot
    uint32_t w = *(uint32_t*)(s + g_width);
    if (!w) return r;
    uint32_t c = (uint32_t)out[0];
    uint32_t block = (c / w >> 5) * *(uint32_t*)(s + g_blocks_per_row) + ((c % w) >> 5);
    uint32_t* slots = *(uint32_t**)(*(uint8_t**)(s + g_table) + (size_t)block * 24);
    if (slots) {
        uint64_t i = ((uint64_t)slots[out[1]] << 10) + (uint32_t)out[2];
        t_cells->push_back(*(uint8_t**)(s + g_pool) + i * 32);
    }
    return r;
}

std::atomic<bool> g_on{ false };
std::atomic<int> g_last_cells{ 0 };
std::atomic<int> g_last_raised{ 0 };
std::atomic<ULONGLONG> g_last_ms{ 0 };

std::wstring IniPath() { return ModFilePath(L"mod-menu-settings.ini"); }

} // namespace

bool CompactInit()
{
    g_on = GetPrivateProfileIntW(L"roller", L"full_pack", 0, IniPath().c_str()) != 0;
    auto panel = SigFindAll(kPanelReadSig);
    if (panel.size() != 1) {
        Log("roller: %zu match(es) for the roller panel's ground reading, need 1 -- off", panel.size());
        return false;
    }
    uint8_t* read = SigRel32(panel[0] + 19);
    if (!SigInCode(read, 0x1000) || SigFindIn(kReadPrologue, read, read + 15).size() != 1) {
        Log("roller: the ground reading looks different -- off");
        return false;
    }
    auto look = SigFindIn(kLookupSig, read, read + 0x800);
    auto column = SigFindIn(kColumnSig, read, read + 0x1000);
    if (look.size() != 1 || column.size() != 1 || SigU32(column[0] + 5) != SigU32(look[0] + 3)) {
        Log("roller: the ground reading's cell lookup matched %zu and column call %zu, need 1 each on one grid -- off",
            look.size(), column.size());
        return false;
    }
    g_column = (ColumnFn)SigRel32(column[0] + 10);
    auto cap = SigFindAll(kCapSig);
    if (cap.size() != 1) {
        Log("roller: %zu match(es) for the panel's percent, need 1 -- off", cap.size());
        return false;
    }
    uint8_t* l = look[0];
    g_width = SigU32(l + 37);
    g_blocks_per_row = SigU32(l + 48);
    g_table = SigU32(l + 60);
    g_pool = SigU32(l + kLookupSigLen);
    g_materials = SigU32(cap[0] + 3);
    g_cap = SigU32(cap[0] + 23);
    if (g_cap >= kMaterialRow) {
        Log("roller: the material's cap at row +0x%X looks wrong -- off", g_cap);
        return false;
    }
    uint8_t* lookup = SigRel32(l + 12);
    if (MH_CreateHook(lookup, (void*)&HookedLookup, (void**)&g_orig_lookup) != MH_OK || MH_EnableHook(lookup) != MH_OK) {
        Log("roller: could not hook the cell lookup -- off");
        return false;
    }
    g_read = (ReadFn)read;
    g_ok = true;
    Log("roller: ground reading at exe+0x%llX, cell lookup exe+0x%llX; cells W +0x%X, table +0x%X, pool +0x%X; "
        "material cap row +0x%X",
        SigRva(read), SigRva(lookup), g_width, g_table, g_pool, g_cap);
    return true;
}

void CompactOnTick(void* state)
{
    if (!g_ok || !g_on || !state) return;
    std::string name;
    uint8_t* machine = (uint8_t*)TeleportDrivenVehicle(state, &name);
    if (!machine) return;
    // READ takes a roller: its spec at +0x1028 and its drum flags at +0x418 (it looks at the first one
    // or two; the roller's list is 4 bytes long).
    if (name.find("compactor") == std::string::npos && name.find("roller") == std::string::npos) return;
    if (IsBadReadPtr(machine, 0x1030) || !*(void**)(machine + 0x1028)) return;
    uint8_t* drums = *(uint8_t**)(machine + 0x418);
    uint8_t* drums_end = *(uint8_t**)(machine + 0x420);
    if (!drums || drums_end <= drums || drums_end - drums > 64) return;

    std::vector<uint8_t*> cells;
    alignas(16) uint8_t reading[256] = {};
    t_state = (uint8_t*)state;
    t_cells = &cells;
    g_read(reading, state, machine);
    t_cells = nullptr;
    if (cells.empty() || !reading[0]) return; // the drum is off the ground

    // The panel's percent is the cells' average packing over the cap of the one material it reports
    // (the reading's, chosen among the layers near the surface), so every cell is raised to that cap.
    uint8_t* mats = *(uint8_t**)((uint8_t*)state + g_materials);
    uint8_t* mats_end = *(uint8_t**)((uint8_t*)state + g_materials + 8);
    size_t count = mats && mats_end > mats ? (mats_end - mats) / kMaterialRow : 0;
    const int mat = *(int*)(reading + 4);
    if (mat < 0 || (size_t)mat >= count) return;
    float cap = *(float*)(mats + (size_t)mat * kMaterialRow + g_cap);
    if (!(cap > 0.f)) return;
    const uint32_t want = cap >= 1.f ? 65535u : (uint32_t)std::ceil(cap * 65535.f);
    int raised = 0;
    for (uint8_t* rec : cells) {
        uint16_t* pack = (uint16_t*)(rec + 0x08);
        if (*pack < want) {
            *pack = (uint16_t)want;
            ++raised;
        }
    }
    g_last_cells = (int)cells.size();
    g_last_raised = raised;
    g_last_ms = GetTickCount64();
}

void CompactUI()
{
    ImGui::SeparatorText("Roller");
    if (!g_ok) {
        ImGui::TextDisabled("Not available in this game version (see the log).");
        return;
    }
    bool on = g_on;
    if (ImGui::Checkbox("Pack to 100% in one pass", &on)) {
        g_on = on;
        WritePrivateProfileStringW(L"roller", L"full_pack", on ? L"1" : L"0", IniPath().c_str());
        Log("roller: full packing %s", on ? "on" : "off");
    }
    ImGui::SetItemTooltip("While you drive the roller, the ground under its drum is packed to its\n"
                          "material's full packing: the panel's GROUND line shows 100%.");
    if (on && GetTickCount64() - g_last_ms < 1000)
        ImGui::TextDisabled("Drum on %d cell(s), %d packed this tick", g_last_cells.load(), g_last_raised.load());
}

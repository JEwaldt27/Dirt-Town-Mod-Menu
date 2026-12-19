// Fill the truck's bed (game build 0.2.0 25c710534b58).
//
// When a save loads, the site loader goes through the machines and gives each one that was carrying
// something its load back:
//   lea rdx, [rax+0x170] (the load's material name); vmovsd [rsp+..], xmm3 (its m3); call MATERIAL;
//   vmovsd xmm3, [rsp+..]; mov r8d, eax; mov rdx, rdi; mov rcx, r12; call LAY
// LAY (0x14119DD40) is  double Lay(State*, Machine*, int material, double m3):  it finds the machine's
// container (a hook truck's carried body through its link), lays that much material in it as a settled
// load, and returns the m3 laid (0 when the machine has no container). It logs
//   "%s: %.2f m3 of %s laid in %s's %s at tick %d, %.2f m3 aboard"
// It first walks the machines list at state+0x15110 (mov rax, [rcx+0x15118] ... mov rdx, [rcx+0x15110]),
// the same list the teleport code reads, so the vehicle you drive is passed as is.
//
// Materials are a std::vector of 0x170-byte rows at state+0x31D8, each starting with its name (a
// libstdc++ std::string). The game's own by-name lookup ends the program on a name it doesn't have,
// so the names are read here instead. Its offset comes from Lay's helper:
//   imul rax, r15, 0x170; add rax, [rbx+MATERIALS]
#include "truckload.h"
#include "log.h"
#include "sig.h"
#include "teleport.h"
#include "imgui.h"
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace {

const char* kLayCallSig =
    "48 8D 90 70 01 00 00 C5 FB 11 9C 24 ?? ?? ?? ?? E8 ?? ?? ?? ?? C5 FB 10 9C 24 ?? ?? ?? ?? "
    "41 89 C0 48 89 FA 4C 89 E1 E8 ?? ?? ?? ??";
const char* kLayPrologue = "41 55 41 54 55 57 56 53 48 81 EC";
// mov rax, [rcx+LIST+8]; vmovdqu [rsp+0x70], ymm5; mov rbx, rdx; mov rbp, rcx; mov edi, r8d; vmovq xmm5, rdx;
// mov rdx, [rcx+LIST]
const char* kLayListSig =
    "48 8B 81 ?? ?? ?? ?? C5 FE 7F 6C 24 70 48 89 D3 48 89 CD 44 89 C7 C4 E1 F9 6E EA 48 8B 91 ?? ?? ?? ??";
const char* kMaterialsSig = "49 69 C7 70 01 00 00 48 03 83 ?? ?? ?? ??";
constexpr size_t kMaterialRow = 0x170;

using LayFn = double (*)(void* state, void* machine, int material, double m3);
LayFn g_lay = nullptr;
uint32_t g_materials = 0;
bool g_ok = false;

std::mutex g_mx;   // everything below, between the menu and the tick
std::vector<std::string> g_names;      // the site's materials, seen by the tick
ULONGLONG g_seen_ms = 0;
std::string g_driving;                 // what the player drives, "" on foot
std::string g_pick = "dirt";           // menu
float g_amount = 10.f;
bool g_request = false;
std::string g_status;

std::wstring IniPath() { return ModFilePath(L"mod-menu-settings.ini"); }

void Load()
{
    wchar_t buf[64];
    GetPrivateProfileStringW(L"truckload", L"material", L"dirt", buf, 64, IniPath().c_str());
    char a[64];
    WideCharToMultiByte(CP_UTF8, 0, buf, -1, a, sizeof a, nullptr, nullptr);
    g_pick = a[0] ? a : "dirt";
    GetPrivateProfileStringW(L"truckload", L"amount", L"10", buf, 64, IniPath().c_str());
    g_amount = (float)_wtof(buf);
    if (!(g_amount >= 0.5f && g_amount <= 20.f)) g_amount = 10.f;
}

void Save()
{
    wchar_t w[64];
    MultiByteToWideChar(CP_UTF8, 0, g_pick.c_str(), -1, w, 64);
    WritePrivateProfileStringW(L"truckload", L"material", w, IniPath().c_str());
    swprintf(w, 64, L"%.1f", g_amount);
    WritePrivateProfileStringW(L"truckload", L"amount", w, IniPath().c_str());
}

// The site's material names, in the game's order (the index is the material number).
bool ReadMaterials(void* state, std::vector<std::string>& out)
{
    out.clear();
    auto* vec = (uint8_t**)((uint8_t*)state + g_materials);
    uint8_t* begin = vec[0];
    uint8_t* end = vec[1];
    if (!begin || end < begin || (size_t)(end - begin) % kMaterialRow || (end - begin) / kMaterialRow > 256)
        return false;
    for (uint8_t* row = begin; row < end; row += kMaterialRow) {
        const char* p = *(const char**)row;
        size_t n = *(size_t*)(row + 8);
        if (!p || n == 0 || n > 64 || IsBadReadPtr(p, n)) return false;
        out.emplace_back(p, n);
    }
    return true;
}

} // namespace

bool TruckLoadInit()
{
    Load();
    auto hits = SigFindAll(kLayCallSig);
    if (hits.size() != 1) {
        Log("truckload: %zu match(es) for the save loader's load call, need exactly 1 -- off", hits.size());
        return false;
    }
    uint8_t* lay = SigRel32(hits[0] + 40);
    if (!SigInCode(lay, 0x40) || SigFindIn(kLayPrologue, lay, lay + 11).size() != 1) {
        Log("truckload: the load routine looks different -- off");
        return false;
    }
    // Lay must walk the same machines list the teleport code reads.
    auto list = SigFindIn(kLayListSig, lay, lay + 0x60);
    unsigned machines = TeleportMachinesOffset();
    if (list.empty() || !machines || SigU32(list[0] + 3) != machines + 8 || SigU32(list[0] + 30) != machines) {
        Log("truckload: the load routine's machine list doesn't match (teleport's 0x%X) -- off", machines);
        return false;
    }
    auto mat = SigFindIn(kMaterialsSig, lay - 0x400, lay);
    if (mat.size() != 1) {
        Log("truckload: the materials list was not found -- off");
        return false;
    }
    g_materials = SigU32(mat[0] + 10);
    g_lay = (LayFn)lay;
    g_ok = true;
    Log("truckload: load routine at exe+0x%llX, materials at site+0x%X", SigRva(lay), g_materials);
    return true;
}

void TruckLoadOnTick(void* state)
{
    if (!g_ok || !state) return;
    std::string driving;
    void* truck = TeleportDrivenVehicle(state, &driving);
    std::vector<std::string> names;
    bool have_names = ReadMaterials(state, names);

    std::lock_guard<std::mutex> lock(g_mx);
    g_seen_ms = GetTickCount64();
    g_driving = truck ? driving : "";
    if (have_names) g_names = names;
    if (!g_request) return;
    g_request = false;
    if (!truck) {
        g_status = "Get in the dump truck first.";
        return;
    }
    int material = -1;
    for (size_t i = 0; i < names.size(); ++i)
        if (names[i] == g_pick) material = (int)i;
    if (!have_names || material < 0) {
        g_status = "This site has no " + g_pick + ".";
        return;
    }
    double laid = g_lay(state, truck, material, (double)g_amount);
    char buf[160];
    if (laid > 0) snprintf(buf, sizeof buf, "Laid %.1f m3 of %s in the %s.", laid, g_pick.c_str(), driving.c_str());
    else snprintf(buf, sizeof buf, "The %s has no bed to fill.", driving.c_str());
    g_status = buf;
    Log("truckload: %.2f m3 of %s asked, %.2f laid in %s", g_amount, g_pick.c_str(), laid, driving.c_str());
}

void TruckLoadUI()
{
    ImGui::SeparatorText("Truck bed");
    if (!g_ok) {
        ImGui::TextDisabled("Not available in this game version (see the log).");
        return;
    }
    std::lock_guard<std::mutex> lock(g_mx);
    bool in_site = g_seen_ms && GetTickCount64() - g_seen_ms < 1000;
    if (!in_site) {
        ImGui::TextDisabled("Load into a site to fill a truck.");
        return;
    }
    if (ImGui::BeginCombo("Material", g_pick.c_str())) {
        for (const auto& n : g_names)
            if (ImGui::Selectable(n.c_str(), n == g_pick)) { g_pick = n; Save(); }
        ImGui::EndCombo();
    }
    if (ImGui::SliderFloat("Amount", &g_amount, 0.5f, 20.f, "%.1f m3")) Save();
    ImGui::SetItemTooltip("The dump truck's body holds about 10 m3 level with its sides.");
    bool can = !g_driving.empty();
    if (!can) ImGui::BeginDisabled();
    if (ImGui::Button("Fill my truck's bed")) { g_request = true; g_status.clear(); }
    if (!can) ImGui::EndDisabled();
    ImGui::SameLine();
    if (can) ImGui::TextDisabled("Driving: %s", g_driving.c_str());
    else ImGui::TextDisabled("Get in the dump truck.");
    if (!g_status.empty()) ImGui::TextUnformatted(g_status.c_str());
}

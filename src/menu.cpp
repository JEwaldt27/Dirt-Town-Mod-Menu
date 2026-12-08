#include "menu.h"
#include "game.h"
#include "teleport.h"
#include "speed.h"
#include "spots.h"
#include "minimap.h"
#include "waypoints.h"
#include "livemap.h"
#include "imgui.h"
#include <atomic>
#include <cstdio>
#include <string>
#include <vector>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace {
std::atomic<bool> g_open{ false };

// Money tab
double g_custom = 10000.0;
double g_set_value = 1000000.0;
double g_remove = 10000.0;
bool g_floor_zero = true;

// Teleport tab
double g_tp_x = 0.0, g_tp_z = 0.0;
float g_nudge = 10.f;
char g_spot_name[32] = "";
char g_machine_filter[32] = "";

bool ContainsNoCase(const std::string& hay, const char* needle)
{
    if (!*needle) return true;
    auto it = std::search(hay.begin(), hay.end(), needle, needle + strlen(needle),
                          [](char a, char b) { return std::tolower((unsigned char)a) == std::tolower((unsigned char)b); });
    return it != hay.end();
}

// List of machines on the site with a button to teleport beside each.
void MachinesSection(const TeleportStatus& st)
{
    ImGui::SeparatorText("Machines");
    if (!st.machines_available) {
        ImGui::TextDisabled("Teleport to machine not available (see the log).");
        return;
    }
    ImGui::SetNextItemWidth(200);
    ImGui::InputTextWithHint("##mfilter", "filter by name", g_machine_filter, sizeof g_machine_filter);
    ImGui::SameLine();
    ImGui::TextDisabled("%zu on site", st.machines.size());
    float dist = st.machine_distance;
    ImGui::SetNextItemWidth(200);
    if (ImGui::SliderFloat("Distance from vehicle", &dist, 1.0f, 30.0f, "%.1f m"))
        TeleportSetMachineDistance(dist);
    ImGui::SetItemTooltip("How far from a drivable vehicle you land, on the side facing you.\n"
                          "Stations (forward station, crusher) find a clear spot by themselves.");

    struct Row { const TeleportMachine* m; double dist; };
    std::vector<Row> rows;
    for (auto& m : st.machines)
        if (ContainsNoCase(m.name, g_machine_filter))
            rows.push_back({ &m, std::hypot(m.x - st.x, m.z - st.z) });
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.dist < b.dist; });

    if (rows.empty()) {
        ImGui::TextDisabled(st.machines.empty() ? "No machines on this site." : "No machines match the filter.");
        return;
    }
    float row_h = ImGui::GetFrameHeightWithSpacing();
    float h = std::min<float>((float)rows.size(), 8.f) * row_h + ImGui::GetStyle().WindowPadding.y;
    if (ImGui::BeginChild("##machines", ImVec2(0, h), ImGuiChildFlags_Borders)) {
        for (auto& r : rows) {
            ImGui::PushID((void*)r.m->id);
            ImGui::BeginDisabled(!st.on_foot);
            if (ImGui::SmallButton("Go")) TeleportToMachine(r.m->id, r.m->name);
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (st.on_foot)
                ImGui::Text("%s  (%.0f m)", r.m->name.c_str(), r.dist);
            else
                ImGui::Text("%s", r.m->name.c_str());
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
}

void MoneyTab()
{
    GameStatus st = GameGetStatus();
    if (!st.hooked) {
        ImGui::TextColored(ImVec4(1, .4f, .4f, 1), "Money hook not active.");
        ImGui::TextWrapped("The game may have updated. See \"Mod Menu Files\\mod-menu.log\" in the game folder.");
    } else if (!st.in_site) {
        ImGui::TextDisabled("Load into a site to edit money.");
    } else {
        ImGui::Text("Balance:  $%.0f", st.balance);
        ImGui::TextDisabled("Earned:   $%.0f   tick %d", st.earned, st.tick);
    }

    ImGui::BeginDisabled(!st.hooked || !st.in_site);
    ImGui::SeparatorText("Add money");
    const double presets[] = { 1000, 10000, 100000, 1000000 };
    const char* labels[] = { "+1K", "+10K", "+100K", "+1M" };
    for (int i = 0; i < 4; ++i) {
        if (i) ImGui::SameLine();
        if (ImGui::Button(labels[i], ImVec2(70, 0))) GameAddMoney(presets[i]);
    }
    ImGui::SetNextItemWidth(160);
    ImGui::InputDouble("##custom", &g_custom, 0, 0, "%.0f");
    ImGui::SameLine();
    if (ImGui::Button("Add")) GameAddMoney(g_custom);

    ImGui::SeparatorText("Remove money");
    const char* minus_labels[] = { "-1K", "-10K", "-100K", "-1M" };
    for (int i = 0; i < 4; ++i) {
        if (i) ImGui::SameLine();
        if (ImGui::Button(minus_labels[i], ImVec2(70, 0))) GameRemoveMoney(presets[i], g_floor_zero);
    }
    ImGui::SetNextItemWidth(160);
    ImGui::InputDouble("##remove", &g_remove, 0, 0, "%.0f");
    ImGui::SameLine();
    if (ImGui::Button("Remove")) GameRemoveMoney(g_remove, g_floor_zero);
    ImGui::Checkbox("Don't go below $0", &g_floor_zero);

    ImGui::SeparatorText("Set balance");
    ImGui::SetNextItemWidth(160);
    ImGui::InputDouble("##set", &g_set_value, 0, 0, "%.0f");
    ImGui::SameLine();
    if (ImGui::Button("Set")) GameSetMoney(g_set_value);
    ImGui::EndDisabled();
}

void TeleportTab()
{
    TeleportStatus st = TeleportGetStatus();
    if (!st.available) {
        ImGui::TextColored(ImVec4(1, .4f, .4f, 1), "Teleport not available.");
        ImGui::TextWrapped("The game may have updated. See \"Mod Menu Files\\mod-menu.log\" in the game folder.");
        return;
    }
    if (!st.in_site) {
        ImGui::TextDisabled("Load into a site to teleport.");
        return;
    }
    if (st.on_foot)
        ImGui::Text("You:  X %.1f   Y %.1f   Z %.1f", st.x, st.y, st.z);
    else
        ImGui::TextColored(ImVec4(1, .8f, .3f, 1), "Step out of the machine to teleport.");
    ImGui::TextDisabled("Map:  X %.0f to %.0f,  Z %.0f to %.0f", st.map_x0, st.map_x1, st.map_z0, st.map_z1);

    ImGui::BeginDisabled(!st.on_foot);

    ImGui::SeparatorText("Go to");
    ImGui::SetNextItemWidth(110);
    ImGui::InputDouble("X##tp", &g_tp_x, 0, 0, "%.1f");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110);
    ImGui::InputDouble("Z##tp", &g_tp_z, 0, 0, "%.1f");
    if (ImGui::Button("Teleport")) TeleportTo(g_tp_x, g_tp_z);
    ImGui::SameLine();
    if (ImGui::Button("Use my position")) { g_tp_x = st.x; g_tp_z = st.z; }
    ImGui::SameLine();
    if (ImGui::Button("Map centre"))
        TeleportTo((st.map_x0 + st.map_x1) * 0.5, (st.map_z0 + st.map_z1) * 0.5);

    ImGui::SeparatorText("Nudge");
    ImGui::SetNextItemWidth(110);
    ImGui::InputFloat("metres", &g_nudge, 0, 0, "%.0f");
    if (ImGui::Button("-X", ImVec2(50, 0))) TeleportTo(st.x - g_nudge, st.z);
    ImGui::SameLine();
    if (ImGui::Button("+X", ImVec2(50, 0))) TeleportTo(st.x + g_nudge, st.z);
    ImGui::SameLine();
    if (ImGui::Button("-Z", ImVec2(50, 0))) TeleportTo(st.x, st.z - g_nudge);
    ImGui::SameLine();
    if (ImGui::Button("+Z", ImVec2(50, 0))) TeleportTo(st.x, st.z + g_nudge);

    ImGui::EndDisabled();
    MachinesSection(st); // browsable in a machine too; its Go buttons need you on foot

    ImGui::BeginDisabled(!st.on_foot);
    ImGui::SeparatorText("Saved spots");
    SpotsView sv = SpotsGet();
    if (!sv.known) {
        ImGui::EndDisabled();
        ImGui::TextWrapped("Waiting to see which map and save are loaded. "
                           "Spots work after the next site load (load your save again).");
    } else {
        ImGui::TextDisabled("%s  |  %s", sv.site.c_str(), sv.save.empty() ? "not saved yet" : sv.save.c_str());
        ImGui::SetNextItemWidth(160);
        ImGui::InputTextWithHint("##spotname", "name (optional)", g_spot_name, sizeof g_spot_name);
        ImGui::SameLine();
        if (ImGui::Button("Save here")) {
            std::string name = g_spot_name[0] ? g_spot_name : "Spot " + std::to_string(sv.spots.size() + 1);
            SpotsAdd(name, st.x, st.z);
            g_spot_name[0] = 0;
        }
        ImGui::EndDisabled();

        int remove = -1;
        for (int i = 0; i < (int)sv.spots.size(); ++i) {
            const Spot& sp = sv.spots[i];
            ImGui::PushID(i);
            ImGui::BeginDisabled(!st.on_foot);
            if (ImGui::SmallButton("Go")) TeleportTo(sp.x, sp.z);
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::SmallButton("X")) remove = i;
            ImGui::SetItemTooltip("Delete this spot");
            ImGui::SameLine();
            ImGui::Text("%s  (%.0f, %.0f)", sp.name.c_str(), sp.x, sp.z);
            ImGui::PopID();
        }
        if (remove >= 0) SpotsRemove((size_t)remove);
        if (sv.spots.empty()) ImGui::TextDisabled("None yet for this map and save.");
        else if (sv.save.empty()) ImGui::TextDisabled("They move to your save when the game first saves.");
    }

    if (!st.last.empty()) {
        ImGui::Separator();
        ImGui::TextWrapped("%s", st.last.c_str());
    }
}

void PlayerTab()
{
    SpeedStatus st = SpeedGetStatus();
    if (!st.available) {
        ImGui::TextColored(ImVec4(1, .4f, .4f, 1), "Speed multiplier not available.");
        ImGui::TextWrapped("The game may have updated. See \"Mod Menu Files\\mod-menu.log\" in the game folder.");
        return;
    }

    ImGui::SeparatorText("Run speed");
    float m = st.multiplier;
    ImGui::SetNextItemWidth(260);
    if (ImGui::SliderFloat("##speed", &m, 0.25f, 10.f, "%.2fx", ImGuiSliderFlags_Logarithmic)) SpeedSetMultiplier(m);
    const float presets[] = { 1.f, 1.5f, 2.f, 3.f, 5.f };
    const char* labels[] = { "1x", "1.5x", "2x", "3x", "5x" };
    for (int i = 0; i < 5; ++i) {
        if (i) ImGui::SameLine();
        if (ImGui::Button(labels[i], ImVec2(48, 0))) SpeedSetMultiplier(presets[i]);
    }
    bool accel = st.scale_accel;
    if (ImGui::Checkbox("Scale acceleration too", &accel)) SpeedSetScaleAccel(accel);
    ImGui::SetItemTooltip("Off: you reach top speed as slowly as normal, which feels sluggish at high multipliers.");

    if (st.in_site && st.base_walk > 0.f) {
        float w = st.base_walk * st.multiplier;
        float run = st.run > 1.f ? st.run : 1.f, sprint = st.sprint > 1.f ? st.sprint : 1.f;
        ImGui::TextDisabled("Walk %.1f   Run %.1f   Sprint %.1f  m/s", w, w * run, w * sprint);
        ImGui::TextDisabled("(normal: %.1f / %.1f / %.1f)", st.base_walk, st.base_walk * run, st.base_walk * sprint);
    } else {
        ImGui::TextDisabled("Load into a site to see your speeds.");
    }
    ImGui::TextDisabled("On foot only. Lasts until you close the game.");
}

} // namespace

void MenuToggle() { g_open = !g_open; }
bool MenuIsOpen() { return g_open; }

void MenuSetupStyle(float dpi)
{
    if (dpi <= 0.f) dpi = 1.f;
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 6.f;
    s.FrameRounding = 4.f;
    s.WindowPadding = ImVec2(12, 12);
    s.ItemSpacing = ImVec2(8, 8);
    s.ScaleAllSizes(dpi);
    s.FontScaleDpi = dpi;
    s.FontSizeBase = 16.f;
}

void MenuDraw()
{
    WaypointsDraw();
    MinimapDraw(g_open);
    if (!g_open) return;

    ImGui::SetNextWindowPos(ImVec2(40, 40), ImGuiCond_FirstUseEver);
    bool open = true;
    if (!ImGui::Begin("Dirt Town Mod Menu", &open, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        g_open = open;
        return;
    }

    if (ImGui::BeginTabBar("tabs")) {
        if (ImGui::BeginTabItem("Money")) { MoneyTab(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Player")) { PlayerTab(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Teleport")) { TeleportTab(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Waypoints")) { WaypointsTab(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("Map")) { MinimapSettingsUI(); LiveMapSettingsUI(); ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }

    ImGui::Separator();
    ImGui::TextDisabled("Insert / F7 to toggle. Single-player or host only.");
    ImGui::End();
    g_open = open;
}

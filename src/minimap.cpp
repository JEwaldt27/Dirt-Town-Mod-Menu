#include "minimap.h"
#include "log.h"
#include "spots.h"
#include "teleport.h"
#include "waypoints.h"
#include "imgui.h"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

namespace {

// ---- settings (kept in Mod Menu Files\mod-menu-settings.ini) ----------------------

struct Settings {
    std::atomic<bool> enabled{ false };
    int size = 260;      // px
    int range = 120;     // m from the player to the edge of the map
    int corner = 1;      // 0 top-left, 1 top-right, 2 bottom-left, 3 bottom-right
    int opacity = 85;    // %
    bool machines = true;
    bool spots = true;
} S;

const wchar_t* kSection = L"minimap";

std::wstring IniPath() { return ModFilePath(L"mod-menu-settings.ini"); }

int ReadInt(const wchar_t* key, int def, int lo, int hi)
{
    return std::clamp((int)GetPrivateProfileIntW(kSection, key, def, IniPath().c_str()), lo, hi);
}

void WriteInt(const wchar_t* key, int v)
{
    wchar_t buf[16];
    swprintf(buf, 16, L"%d", v);
    WritePrivateProfileStringW(kSection, key, buf, IniPath().c_str());
}

void SaveSettings()
{
    WriteInt(L"enabled", S.enabled ? 1 : 0);
    WriteInt(L"size", S.size);
    WriteInt(L"range", S.range);
    WriteInt(L"corner", S.corner);
    WriteInt(L"opacity", S.opacity);
    WriteInt(L"machines", S.machines ? 1 : 0);
    WriteInt(L"spots", S.spots ? 1 : 0);
}

// ---- terrain grid (game thread writes, render thread reads) -------------------------

constexpr float kMinStep = 2.0f;      // m per cell at most this fine
constexpr int kMaxCells = 256;        // per side
constexpr int kSamplesPerTick = 384;  // a full refresh every few seconds; keeps up with digging

std::mutex g_mutex;
float g_bounds[4] = {};   // the map the grid belongs to
float g_step = 0;         // m per cell
int g_cols = 0, g_rows = 0;
std::vector<float> g_h;   // heights, NaN until sampled
size_t g_next = 0;        // next cell to sample
float g_min = 0, g_max = 0;           // height range from the last full pass
float g_pass_min = 0, g_pass_max = 0; // ...and the pass in progress
bool g_have_range = false;
unsigned g_version = 0;   // full passes completed
std::atomic<bool> g_keep_sampling{ false };

void ResetGrid(const float b[4])
{
    std::copy(b, b + 4, g_bounds);
    float w = b[2] - b[0], h = b[3] - b[1];
    g_step = std::max(kMinStep, std::max(w, h) / kMaxCells);
    g_cols = std::max(1, (int)std::ceil(w / g_step));
    g_rows = std::max(1, (int)std::ceil(h / g_step));
    g_h.assign((size_t)g_cols * g_rows, NAN);
    g_next = 0;
    g_pass_min = INFINITY, g_pass_max = -INFINITY;
    g_have_range = false;
    Log("minimap: map %.0f x %.0f m, %d x %d cells of %.1f m", w, h, g_cols, g_rows, g_step);
}

// Colour for a height (t in 0..1) with a light from the north-west (shade -1..1).
ImU32 TerrainColour(float t, float shade)
{
    // low: dark olive, mid: dirt brown, high: pale sand
    const float lo[3] = { 0.20f, 0.27f, 0.16f }, mid[3] = { 0.45f, 0.36f, 0.23f }, hi[3] = { 0.80f, 0.74f, 0.58f };
    float c[3];
    for (int k = 0; k < 3; ++k)
        c[k] = t < 0.5f ? lo[k] + (mid[k] - lo[k]) * (t * 2) : mid[k] + (hi[k] - mid[k]) * (t * 2 - 1);
    float f = std::clamp(1.0f + shade * 0.35f, 0.55f, 1.45f);
    return ImGui::ColorConvertFloat4ToU32(
        ImVec4(std::min(c[0] * f, 1.f), std::min(c[1] * f, 1.f), std::min(c[2] * f, 1.f), 1.f));
}

void DrawArrow(ImDrawList* dl, ImVec2 c, float angle, float r)
{
    ImVec2 d(std::cos(angle), std::sin(angle)), n(-d.y, d.x);
    ImVec2 tip(c.x + d.x * r, c.y + d.y * r);
    ImVec2 l(c.x - d.x * r * 0.7f + n.x * r * 0.65f, c.y - d.y * r * 0.7f + n.y * r * 0.65f);
    ImVec2 rr(c.x - d.x * r * 0.7f - n.x * r * 0.65f, c.y - d.y * r * 0.7f - n.y * r * 0.65f);
    ImVec2 back(c.x - d.x * r * 0.35f, c.y - d.y * r * 0.35f);
    ImVec2 pts[4] = { tip, l, back, rr };
    dl->AddConvexPolyFilled(pts, 4, IM_COL32(255, 255, 255, 255));
    dl->AddPolyline(pts, 4, IM_COL32(20, 20, 20, 255), ImDrawFlags_Closed, 1.5f);
}

} // namespace

void MinimapInit()
{
    S.enabled = ReadInt(L"enabled", 0, 0, 1) != 0;
    S.size = ReadInt(L"size", 260, 120, 600);
    S.range = ReadInt(L"range", 120, 20, 1000);
    S.corner = ReadInt(L"corner", 1, 0, 3);
    S.opacity = ReadInt(L"opacity", 85, 20, 100);
    S.machines = ReadInt(L"machines", 1, 0, 1) != 0;
    S.spots = ReadInt(L"spots", 1, 0, 1) != 0;
}

void MinimapTick(void* state, float (*ground_height)(void*, float, float), const float b[4])
{
    if ((!S.enabled && !g_keep_sampling) || !ground_height || !(b[2] > b[0]) || !(b[3] > b[1])) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!std::equal(b, b + 4, g_bounds) || g_h.empty()) ResetGrid(b);
    size_t n = g_h.size();
    for (int k = 0; k < kSamplesPerTick; ++k) {
        size_t i = g_next;
        float x = g_bounds[0] + ((float)(i % g_cols) + 0.5f) * g_step;
        float z = g_bounds[1] + ((float)(i / g_cols) + 0.5f) * g_step;
        float y = ground_height(state, x, z);
        if (std::isfinite(y)) {
            g_h[i] = y;
            g_pass_min = std::min(g_pass_min, y);
            g_pass_max = std::max(g_pass_max, y);
        }
        if (++g_next == n) { // a full pass: its range becomes the colour scale
            g_next = 0;
            if (g_pass_max >= g_pass_min) g_min = g_pass_min, g_max = g_pass_max, g_have_range = true;
            ++g_version;
            g_pass_min = INFINITY, g_pass_max = -INFINITY;
        }
    }
}

bool MinimapGetTerrain(MinimapTerrain& out)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_h.empty() || g_step <= 0) return false;
    std::copy(g_bounds, g_bounds + 4, out.bounds);
    out.step = g_step;
    out.cols = g_cols;
    out.rows = g_rows;
    out.lo = g_have_range ? g_min : g_pass_min;
    out.hi = g_have_range ? g_max : g_pass_max;
    if (!(out.hi >= out.lo)) out.lo = out.hi = 0;
    out.version = g_version;
    out.heights = g_h;
    return true;
}

void MinimapKeepSampling(bool on) { g_keep_sampling = on; }

void MinimapDraw(bool menu_open)
{
    if (!S.enabled) return;
    TeleportStatus st = TeleportGetStatus();
    if (!st.available || !st.in_site || !st.you_valid) return;

    const float size = (float)S.size, half = size * 0.5f, pad = 16.f;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    bool right = S.corner & 1, bottom = S.corner & 2;
    ImVec2 pos(right ? vp->WorkPos.x + vp->WorkSize.x - pad : vp->WorkPos.x + pad,
               bottom ? vp->WorkPos.y + vp->WorkSize.y - pad : vp->WorkPos.y + pad);
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always, ImVec2(right ? 1.f : 0.f, bottom ? 1.f : 0.f));
    ImGui::SetNextWindowSize(ImVec2(size, size), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(S.opacity / 100.f);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoScrollWithMouse;
    if (!menu_open) flags |= ImGuiWindowFlags_NoInputs;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 4.f);
    bool visible = ImGui::Begin("##minimap", nullptr, flags);
    ImGui::PopStyleVar(2);
    if (!visible) { ImGui::End(); return; }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetWindowPos(), p1(p0.x + size, p0.y + size), c(p0.x + half, p0.y + half);
    const float scale = half / (float)S.range; // px per m
    // Top-down: +X to the right, +Z down the screen.
    auto ToScreen = [&](double x, double z) {
        return ImVec2(c.x + (float)((x - st.you_x) * scale), c.y + (float)((z - st.you_z) * scale));
    };
    auto ToWorld = [&](ImVec2 p, double& x, double& z) {
        x = st.you_x + (p.x - c.x) / scale;
        z = st.you_z + (p.y - c.y) / scale;
    };
    const float alpha = S.opacity / 100.f;
    dl->PushClipRect(p0, p1, true);

    // Terrain.
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!g_h.empty() && g_step > 0) {
            float lo = g_have_range ? g_min : g_pass_min, hi = g_have_range ? g_max : g_pass_max;
            float span = hi > lo ? hi - lo : 1.f;
            double r = S.range * 1.5; // the corners of the square too
            int i0 = std::max(0, (int)std::floor((st.you_x - r - g_bounds[0]) / g_step));
            int i1 = std::min(g_cols - 1, (int)std::floor((st.you_x + r - g_bounds[0]) / g_step));
            int j0 = std::max(0, (int)std::floor((st.you_z - r - g_bounds[1]) / g_step));
            int j1 = std::min(g_rows - 1, (int)std::floor((st.you_z + r - g_bounds[1]) / g_step));
            // Large views: merge cells so the map never draws more than ~128 x 128 rectangles.
            int stride = std::max(1, (int)std::ceil((double)std::max(i1 - i0, j1 - j0) / 128.0));
            for (int j = j0; j <= j1; j += stride)
                for (int i = i0; i <= i1; i += stride) {
                    float h = g_h[(size_t)j * g_cols + i];
                    if (std::isnan(h)) continue;
                    // Slope towards the north-west light: higher than the cell up-left is lit.
                    float hw = i >= stride ? g_h[(size_t)j * g_cols + i - stride] : h;
                    float hn = j >= stride ? g_h[(size_t)(j - stride) * g_cols + i] : h;
                    if (std::isnan(hw)) hw = h;
                    if (std::isnan(hn)) hn = h;
                    float shade = std::clamp(((h - hw) + (h - hn)) / (g_step * stride) * 1.5f, -1.f, 1.f);
                    ImU32 col = TerrainColour(std::clamp((h - lo) / span, 0.f, 1.f), shade);
                    col = (col & 0x00FFFFFF) | ((ImU32)(alpha * 255) << 24);
                    ImVec2 a = ToScreen(g_bounds[0] + i * g_step, g_bounds[1] + j * g_step);
                    ImVec2 b = ToScreen(g_bounds[0] + (i + stride) * g_step, g_bounds[1] + (j + stride) * g_step);
                    dl->AddRectFilled(ImVec2(std::floor(a.x), std::floor(a.y)), ImVec2(std::ceil(b.x), std::ceil(b.y)),
                                      col);
                }
        }
    }

    // Edge of the playable area.
    dl->AddRect(ToScreen(st.map_x0, st.map_z0), ToScreen(st.map_x1, st.map_z1), IM_COL32(230, 70, 60, 220), 0.f, 0,
                2.f);

    // Markers, remembering what's under the mouse.
    ImVec2 mouse = ImGui::GetIO().MousePos;
    bool hovered = menu_open && ImGui::IsWindowHovered();
    std::string hover_name;
    float hover_d2 = 8.f * 8.f;
    const TeleportMachine* hover_machine = nullptr;
    auto Hover = [&](ImVec2 p, const std::string& name, const TeleportMachine* m) {
        float dx = p.x - mouse.x, dy = p.y - mouse.y, d2 = dx * dx + dy * dy;
        if (hovered && d2 < hover_d2) hover_d2 = d2, hover_name = name, hover_machine = m;
    };

    // The waypoint route.
    {
        WaypointsView wv = WaypointsGet();
        const ImU32 route = IM_COL32(64, 224, 255, 230);
        for (size_t i = 0; i + 1 < wv.points.size(); ++i)
            dl->AddLine(ToScreen(wv.points[i].x, wv.points[i].z), ToScreen(wv.points[i + 1].x, wv.points[i + 1].z), route,
                        2.5f);
        if (wv.loop && wv.points.size() >= 3)
            dl->AddLine(ToScreen(wv.points.back().x, wv.points.back().z), ToScreen(wv.points[0].x, wv.points[0].z), route,
                        2.5f);
        for (size_t i = 0; i < wv.points.size(); ++i) {
            ImVec2 p = ToScreen(wv.points[i].x, wv.points[i].z);
            dl->AddCircleFilled(p, 5.f, route);
            dl->AddCircle(p, 5.f, IM_COL32(0, 30, 40, 255), 0, 1.5f);
            char num[8];
            snprintf(num, sizeof num, "%zu", i + 1);
            dl->AddText(ImVec2(p.x + 6, p.y - 8), IM_COL32(255, 255, 255, 230), num);
            Hover(p, "Waypoint " + std::string(num), nullptr);
        }
    }

    if (S.spots) {
        SpotsView sv = SpotsGet();
        for (auto& sp : sv.spots) {
            ImVec2 p = ToScreen(sp.x, sp.z);
            ImVec2 d[4] = { { p.x, p.y - 5 }, { p.x + 5, p.y }, { p.x, p.y + 5 }, { p.x - 5, p.y } };
            dl->AddConvexPolyFilled(d, 4, IM_COL32(80, 220, 255, 255));
            dl->AddPolyline(d, 4, IM_COL32(10, 30, 40, 255), ImDrawFlags_Closed, 1.f);
            Hover(p, "Spot: " + (sp.name.empty() ? std::string("(unnamed)") : sp.name), nullptr);
        }
    }
    if (S.machines) {
        for (auto& m : st.machines) {
            if (m.id == st.you_id) continue; // that's you
            ImVec2 p = ToScreen(m.x, m.z);
            ImU32 col = m.station ? IM_COL32(255, 150, 40, 255) : IM_COL32(255, 220, 60, 255);
            dl->AddRectFilled(ImVec2(p.x - 4, p.y - 4), ImVec2(p.x + 4, p.y + 4), col);
            dl->AddRect(ImVec2(p.x - 4, p.y - 4), ImVec2(p.x + 4, p.y + 4), IM_COL32(30, 20, 0, 255));
            Hover(p, m.name, &m);
        }
    }

    // You.
    if (st.heading_valid)
        DrawArrow(dl, c, st.heading, 8.f);
    else {
        dl->AddCircleFilled(c, 5.f, IM_COL32(255, 255, 255, 255));
        dl->AddCircle(c, 5.f, IM_COL32(20, 20, 20, 255), 0, 1.5f);
    }

    // Scale.
    char label[32];
    snprintf(label, sizeof label, "%d m", S.range);
    dl->AddText(ImVec2(p0.x + 6, p1.y - ImGui::GetTextLineHeight() - 4), IM_COL32(255, 255, 255, 220), label);

    dl->PopClipRect();
    dl->AddRect(p0, p1, IM_COL32(0, 0, 0, 200), 4.f, 0, 2.f);

    // Hover and double-click (menu open only).
    if (hovered) {
        double wx, wz;
        ToWorld(mouse, wx, wz);
        bool can_go = st.on_foot;
        if (!hover_name.empty()) {
            ImGui::SetTooltip("%s%s", hover_name.c_str(),
                              hover_machine && can_go ? "\nDouble-click to teleport beside it" : "");
            if (hover_machine && can_go && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                TeleportToMachine(hover_machine->id, hover_machine->name);
        } else {
            ImGui::SetTooltip("X %.1f   Z %.1f%s\nRight-click to add a waypoint", wx, wz,
                              can_go ? "\nDouble-click to teleport here" : "");
            if (can_go && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) TeleportTo(wx, wz);
        }
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) WaypointsAdd(wx, wz);
        // Wheel zooms.
        float wheel = ImGui::GetIO().MouseWheel;
        if (wheel != 0.f) {
            S.range = std::clamp((int)std::lround(S.range * (wheel > 0 ? 0.8 : 1.25)), 20, 1000);
            WriteInt(L"range", S.range);
        }
    }
    ImGui::End();
}

void MinimapSettingsUI()
{
    bool on = S.enabled;
    if (ImGui::Checkbox("Show mini-map", &on)) {
        S.enabled = on;
        SaveSettings();
    }
    ImGui::BeginDisabled(!on);
    ImGui::SetNextItemWidth(220);
    ImGui::SliderInt("Size", &S.size, 120, 600, "%d px");
    if (ImGui::IsItemDeactivatedAfterEdit()) SaveSettings();
    ImGui::SetNextItemWidth(220);
    ImGui::SliderInt("Zoom (range)", &S.range, 20, 1000, "%d m", ImGuiSliderFlags_Logarithmic);
    if (ImGui::IsItemDeactivatedAfterEdit()) SaveSettings();
    ImGui::SetItemTooltip("Distance from you to the edge of the mini-map.\nThe mouse wheel over the map zooms too.");
    ImGui::SetNextItemWidth(220);
    ImGui::SliderInt("Opacity", &S.opacity, 20, 100, "%d%%");
    if (ImGui::IsItemDeactivatedAfterEdit()) SaveSettings();
    const char* corners[] = { "Top left", "Top right", "Bottom left", "Bottom right" };
    ImGui::SetNextItemWidth(220);
    if (ImGui::Combo("Corner", &S.corner, corners, 4)) SaveSettings();
    if (ImGui::Checkbox("Machines", &S.machines)) SaveSettings();
    ImGui::SameLine();
    if (ImGui::Checkbox("Saved spots", &S.spots)) SaveSettings();
    ImGui::EndDisabled();

    ImGui::Spacing();
    ImGui::TextDisabled("Arrow: you (points the way you're moving)");
    ImGui::TextDisabled("Yellow: machines   Orange: stations   Blue: saved spots");
    ImGui::TextDisabled("Red line: edge of the map");
    ImGui::TextDisabled("With this menu open: hover the map for names,\ndouble-click to teleport, wheel to zoom.");
}

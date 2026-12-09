#include "keys.h"
#include "waypoints.h"
#include "camera.h"
#include "log.h"
#include "spots.h"
#include "teleport.h"
#include "imgui.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>

namespace {

// ---- settings (mod-menu-settings.ini, [waypoints]) ----------------------------------

struct Settings {
    bool show = true;       // the hologram in the world
    bool loop = false;      // close the route back to the first waypoint
    bool chevrons = true;   // arrows flowing along the route
    bool labels = true;     // number and distance over each waypoint
    float width = 0.8f;     // m, the ribbon
    float beam = 30.0f;     // m, the light over each waypoint
    float distance = 400.f; // m, beyond this nothing is drawn
    float colour[3] = { 0.25f, 0.88f, 1.0f };
} S;

const wchar_t* kSection = L"waypoints";
std::wstring IniPath() { return ModFilePath(L"mod-menu-settings.ini"); }

float ReadF(const wchar_t* key, float def, float lo, float hi)
{
    wchar_t buf[32];
    GetPrivateProfileStringW(kSection, key, L"", buf, 32, IniPath().c_str());
    if (!buf[0]) return def;
    float v = (float)_wtof(buf);
    return std::isfinite(v) ? std::clamp(v, lo, hi) : def;
}

void WriteF(const wchar_t* key, float v)
{
    wchar_t buf[32];
    swprintf(buf, 32, L"%.3f", v);
    WritePrivateProfileStringW(kSection, key, buf, IniPath().c_str());
}

void SaveSettings()
{
    WriteF(L"show", S.show);
    WriteF(L"loop", S.loop);
    WriteF(L"chevrons", S.chevrons);
    WriteF(L"labels", S.labels);
    WriteF(L"width", S.width);
    WriteF(L"beam", S.beam);
    WriteF(L"distance", S.distance);
    WriteF(L"red", S.colour[0]);
    WriteF(L"green", S.colour[1]);
    WriteF(L"blue", S.colour[2]);
}

// ---- the routes ----------------------------------------------------------------------

std::mutex g_mutex; // guards everything below
std::map<std::string, std::vector<Waypoint>> g_all; // "<site> | <save>" -> route
bool g_known = false;
std::string g_key;

struct PathPoint {
    double x, y, z;
    double s; // m along the route
};
std::vector<PathPoint> g_path;  // the route sampled along the ground
std::vector<double> g_wp_y;     // ground height under each waypoint
bool g_dirty = true;            // rebuild the path on the next tick
unsigned g_tick = 0;

std::string g_toast;
ULONGLONG g_toast_ms = 0;

// Spots moved under a new key when a fresh run first saved: follow them.
std::mutex g_move_mutex;
std::vector<std::pair<std::string, std::string>> g_moves;

void Toast(const std::string& s)
{
    g_toast = s;
    g_toast_ms = GetTickCount64();
}

std::wstring FilePath() { return ModFilePath(L"mod-menu-waypoints.txt"); }

void LoadFile()
{
    FILE* f = _wfopen(FilePath().c_str(), L"rb");
    if (!f) return;
    char line[1024];
    size_t n = 0;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#') continue;
        char* t1 = strchr(line, '\t');
        char* t2 = t1 ? strchr(t1 + 1, '\t') : nullptr;
        if (!t1 || !t2) continue;
        *t1 = *t2 = 0;
        g_all[line].push_back({ atof(t1 + 1), atof(t2 + 1) });
        ++n;
    }
    fclose(f);
    Log("waypoints: %zu waypoint(s) for %zu map/save(s) read", n, g_all.size());
}

void SaveFile()
{
    std::wstring path = FilePath(), tmp = path + L".tmp";
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f) { Log("waypoints: cannot write the waypoints file"); return; }
    fputs("# Dirt Town mod menu waypoints, in route order: site | save <TAB> x <TAB> z\n", f);
    for (auto& [key, pts] : g_all)
        for (auto& p : pts) fprintf(f, "%s\t%.3f\t%.3f\n", key.c_str(), p.x, p.z);
    fclose(f);
    MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

// Caller holds no lock: asks the spots module (its own lock) which map/save is loaded.
bool CurrentKey(std::string& key) { return SpotsCurrentKey(key); }

// Caller holds g_mutex.
void ApplyKey(bool known, const std::string& key)
{
    std::vector<std::pair<std::string, std::string>> moves;
    {
        std::lock_guard<std::mutex> lock(g_move_mutex);
        moves.swap(g_moves);
    }
    for (auto& [from, to] : moves) {
        auto it = g_all.find(from);
        if (it == g_all.end() || it->second.empty() || !g_all[to].empty()) continue;
        g_all[to] = it->second;
        g_all.erase(from);
        SaveFile();
        Log("waypoints: route moved from '%s' to '%s'", from.c_str(), to.c_str());
    }
    if (known != g_known || key != g_key) g_dirty = true;
    g_known = known;
    g_key = key;
}

std::vector<Waypoint>* Route() { return g_known ? &g_all[g_key] : nullptr; }

void Changed()
{
    g_dirty = true;
    SaveFile();
}

// The route's segments as waypoint pairs, closing the loop if asked.
template <class F> void ForEachSegment(const std::vector<Waypoint>& w, F f)
{
    for (size_t i = 0; i + 1 < w.size(); ++i) f(w[i], w[i + 1]);
    if (S.loop && w.size() >= 3) f(w.back(), w.front());
}

double RouteLength(const std::vector<Waypoint>& w)
{
    double len = 0;
    ForEachSegment(w, [&](const Waypoint& a, const Waypoint& b) { len += std::hypot(b.x - a.x, b.z - a.z); });
    return len;
}

// Caller holds g_mutex. Game thread.
void Rebuild(void* state, float (*gh)(void*, float, float))
{
    g_dirty = false;
    g_path.clear();
    g_wp_y.clear();
    auto* r = Route();
    if (!r || r->empty()) return;
    auto Height = [&](double x, double z, double fallback) {
        float y = gh(state, (float)x, (float)z);
        return std::isfinite(y) ? (double)y : fallback;
    };
    for (auto& w : *r) g_wp_y.push_back(Height(w.x, w.z, g_wp_y.empty() ? 0.0 : g_wp_y.back()));

    constexpr size_t kMaxSamples = 20000;
    double total = RouteLength(*r);
    double step = std::max(1.0, total / kMaxSamples); // 1 m apart, unless the route is huge
    double s = 0, y = g_wp_y.front();
    ForEachSegment(*r, [&](const Waypoint& a, const Waypoint& b) {
        double len = std::hypot(b.x - a.x, b.z - a.z);
        int n = std::max(1, (int)std::ceil(len / step));
        for (int i = 0; i < n; ++i) {
            double t = (double)i / n, x = a.x + (b.x - a.x) * t, z = a.z + (b.z - a.z) * t;
            y = Height(x, z, y);
            g_path.push_back({ x, y, z, s + len * t });
        }
        s += len;
    });
    // The last point: the end of the route.
    const Waypoint& end = (S.loop && r->size() >= 3) ? r->front() : r->back();
    g_path.push_back({ end.x, Height(end.x, end.z, y), end.z, s });
}

ImU32 Col(float a, float boost = 0.f)
{
    return ImGui::ColorConvertFloat4ToU32(ImVec4(std::min(S.colour[0] + boost, 1.f), std::min(S.colour[1] + boost, 1.f),
                                                 std::min(S.colour[2] + boost, 1.f), std::clamp(a, 0.f, 1.f)));
}

void DrawToast()
{
    if (g_toast.empty() || GetTickCount64() - g_toast_ms > 2500) return;
    float age = (GetTickCount64() - g_toast_ms) / 2500.f, a = age < 0.8f ? 1.f : (1.f - age) / 0.2f;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    ImVec2 sz = ImGui::CalcTextSize(g_toast.c_str()), disp = ImGui::GetIO().DisplaySize;
    ImVec2 p((disp.x - sz.x) * 0.5f, disp.y * 0.12f);
    dl->AddRectFilled(ImVec2(p.x - 12, p.y - 8), ImVec2(p.x + sz.x + 12, p.y + sz.y + 8), IM_COL32(0, 0, 0, (int)(170 * a)),
                      6.f);
    dl->AddText(p, IM_COL32(255, 255, 255, (int)(255 * a)), g_toast.c_str());
}

} // namespace

void WaypointsInit()
{
    S.show = ReadF(L"show", 1, 0, 1) != 0;
    S.loop = ReadF(L"loop", 0, 0, 1) != 0;
    S.chevrons = ReadF(L"chevrons", 1, 0, 1) != 0;
    S.labels = ReadF(L"labels", 1, 0, 1) != 0;
    S.width = ReadF(L"width", 0.8f, 0.2f, 4.f);
    S.beam = ReadF(L"beam", 30.f, 0.f, 150.f);
    S.distance = ReadF(L"distance", 400.f, 50.f, 3000.f);
    S.colour[0] = ReadF(L"red", 0.25f, 0, 1);
    S.colour[1] = ReadF(L"green", 0.88f, 0, 1);
    S.colour[2] = ReadF(L"blue", 1.0f, 0, 1);
    std::lock_guard<std::mutex> lock(g_mutex);
    LoadFile();
    SpotsOnKeyMoved([](const std::string& from, const std::string& to) {
        std::lock_guard<std::mutex> lock(g_move_mutex);
        g_moves.emplace_back(from, to);
    });
}

void WaypointsTick(void* state, float (*gh)(void*, float, float))
{
    std::string key;
    bool known = CurrentKey(key);
    std::lock_guard<std::mutex> lock(g_mutex);
    ApplyKey(known, key);
    if (!gh || !S.show) return;
    // Rebuild when the route changes, and every few seconds so the path follows digging.
    if (g_dirty || ++g_tick % 180 == 0) Rebuild(state, gh);
}

void WaypointsDraw()
{
    // Before our lock: the tick holds teleport's lock while it calls WaypointsTick.
    TeleportStatus st = TeleportGetStatus();
    std::lock_guard<std::mutex> lock(g_mutex);
    DrawToast();
    auto* r = Route();
    if (!S.show || !st.in_site || !r || r->empty() || g_path.empty() || g_wp_y.size() != r->size() ||
        !CameraReady())
        return;
    double cx, cy, cz;
    if (!CameraPosition(cx, cy, cz)) return;

    ImDrawList* dl = ImGui::GetBackgroundDrawList(); // under the menu windows
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const float w = disp.x, h = disp.y, max_d = S.distance, t = (float)ImGui::GetTime();
    const float lim = 4.f * std::max(w, h); // drop shapes thrown far off screen (points just past the camera)
    auto Ok = [&](const ImVec2& p) { return std::fabs(p.x) < lim && std::fabs(p.y) < lim; };
    auto Fade = [&](double d) { // full up to 70% of the draw distance, then out
        double f = (max_d - d) / (max_d * 0.3);
        return (float)std::clamp(f, 0.0, 1.0);
    };
    auto Project = [&](double x, double y, double z, ImVec2& out) {
        return CameraProject(x, y, z, w, h, out.x, out.y) && Ok(out);
    };

    // ---- the ribbon along the ground ----
    const double lift = 0.15, hw = S.width * 0.5;
    const size_t n = g_path.size();
    struct Proj { ImVec2 l, r; bool ok; float fade; };
    std::vector<Proj> pr(n);
    for (size_t i = 0; i < n; ++i) {
        const PathPoint& p = g_path[i];
        double d = std::sqrt((p.x - cx) * (p.x - cx) + (p.y - cy) * (p.y - cy) + (p.z - cz) * (p.z - cz));
        pr[i].fade = Fade(d);
        pr[i].ok = false;
        if (pr[i].fade <= 0.f) continue;
        const PathPoint& a = g_path[i > 0 ? i - 1 : i];
        const PathPoint& b = g_path[i + 1 < n ? i + 1 : i];
        double dx = b.x - a.x, dz = b.z - a.z, len = std::hypot(dx, dz);
        if (len < 1e-6) dx = 1, dz = 0, len = 1;
        double px = -dz / len * hw, pz = dx / len * hw;
        pr[i].ok = Project(p.x + px, p.y + lift, p.z + pz, pr[i].l) && Project(p.x - px, p.y + lift, p.z - pz, pr[i].r);
    }
    for (size_t i = 0; i + 1 < n; ++i) {
        const Proj &a = pr[i], &b = pr[i + 1];
        if (!a.ok || !b.ok) continue;
        float f = std::min(a.fade, b.fade);
        // a slow shimmer running along the route
        float shimmer = 0.5f + 0.5f * std::sin((float)g_path[i].s * 0.35f - t * 3.f);
        ImVec2 quad[4] = { a.l, b.l, b.r, a.r };
        dl->AddConvexPolyFilled(quad, 4, Col((0.16f + 0.10f * shimmer) * f));
        dl->AddLine(a.l, b.l, Col(0.85f * f, 0.25f), 2.f);
        dl->AddLine(a.r, b.r, Col(0.85f * f, 0.25f), 2.f);
    }

    // ---- chevrons flowing along the route ----
    if (S.chevrons) {
        const double spacing = 4.0, speed = 3.0; // m, m/s
        double offset = std::fmod(t * speed, spacing);
        for (size_t i = 0; i + 1 < n; ++i) {
            const PathPoint &a = g_path[i], &b = g_path[i + 1];
            if (pr[i].fade <= 0.f) continue;
            double seg = b.s - a.s;
            if (seg <= 1e-6) continue;
            double first = std::ceil((a.s - offset) / spacing) * spacing + offset;
            for (double s = first; s < b.s; s += spacing) {
                double u = (s - a.s) / seg;
                double x = a.x + (b.x - a.x) * u, y = a.y + (b.y - a.y) * u + lift + 0.05, z = a.z + (b.z - a.z) * u;
                double dx = (b.x - a.x) / seg, dz = (b.z - a.z) / seg; // unit along the path (x/z)
                double px = -dz, pz = dx, c = hw * 0.7, back = hw * 0.9;
                ImVec2 tip, l, r;
                if (!Project(x + dx * back * 0.5, y, z + dz * back * 0.5, tip) ||
                    !Project(x - dx * back * 0.5 + px * c, y, z - dz * back * 0.5 + pz * c, l) ||
                    !Project(x - dx * back * 0.5 - px * c, y, z - dz * back * 0.5 - pz * c, r))
                    continue;
                ImVec2 pts[3] = { l, tip, r };
                dl->AddPolyline(pts, 3, Col(0.95f * pr[i].fade, 0.45f), 0, 2.5f);
            }
        }
    }

    // ---- a beam of light over each waypoint ----
    for (size_t k = 0; k < r->size(); ++k) {
        const Waypoint& wp = (*r)[k];
        double y = g_wp_y[k];
        double d = std::sqrt((wp.x - cx) * (wp.x - cx) + (y - cy) * (y - cy) + (wp.z - cz) * (wp.z - cz));
        float f = std::max(Fade(d), 0.35f); // beams stay faintly visible from afar
        if (d > max_d * 3) continue;
        float pulse = 0.5f + 0.5f * std::sin(t * 3.f + (float)k);
        ImVec2 base, top;
        bool have_base = Project(wp.x, y, wp.z, base);
        if (have_base && S.beam > 0 && Project(wp.x, y + S.beam, wp.z, top)) {
            float thick = std::clamp(900.f / (float)std::max(d, 1.0), 2.f, 18.f);
            dl->AddLine(base, top, Col((0.18f + 0.1f * pulse) * f), thick);
            dl->AddLine(base, top, Col(0.9f * f, 0.4f), std::max(1.5f, thick * 0.2f));
        }
        // a ring on the ground
        if (d < max_d) {
            ImVec2 ring[24];
            int m = 0;
            double rad = 1.2 + 0.3 * pulse;
            for (int j = 0; j < 24; ++j) {
                double a = j * (6.283185307 / 24);
                if (Project(wp.x + std::cos(a) * rad, y + lift, wp.z + std::sin(a) * rad, ring[m])) ++m;
            }
            if (m == 24) dl->AddPolyline(ring, 24, Col(0.9f * f, 0.3f), ImDrawFlags_Closed, 2.5f);
        }
        if (S.labels && have_base) {
            ImVec2 lp;
            if (!Project(wp.x, y + 2.5, wp.z, lp)) lp = base;
            char label[48];
            double you = st.you_valid ? std::hypot(wp.x - st.you_x, wp.z - st.you_z) : d;
            snprintf(label, sizeof label, "%zu  %.0f m", k + 1, you);
            ImVec2 sz = ImGui::CalcTextSize(label);
            ImVec2 p(lp.x - sz.x * 0.5f, lp.y - sz.y);
            dl->AddRectFilled(ImVec2(p.x - 6, p.y - 3), ImVec2(p.x + sz.x + 6, p.y + sz.y + 3),
                              IM_COL32(0, 0, 0, (int)(140 * f)), 4.f);
            dl->AddText(p, IM_COL32(255, 255, 255, (int)(255 * f)), label);
        }
    }
}

WaypointsView WaypointsGet()
{
    std::string key;
    bool known = CurrentKey(key);
    std::lock_guard<std::mutex> lock(g_mutex);
    ApplyKey(known, key);
    WaypointsView v{};
    v.known = g_known;
    v.loop = S.loop;
    if (auto* r = Route()) {
        v.points = *r;
        v.length = RouteLength(*r);
    }
    return v;
}

void WaypointsAdd(double x, double z)
{
    std::string key;
    bool known = CurrentKey(key);
    std::lock_guard<std::mutex> lock(g_mutex);
    ApplyKey(known, key);
    auto* r = Route();
    if (!r) { Toast("Waypoint not placed: load a site first."); return; }
    r->push_back({ x, z });
    Changed();
    char buf[64];
    snprintf(buf, sizeof buf, "Waypoint %zu placed", r->size());
    Toast(buf);
    Log("waypoints: #%zu at (%.2f, %.2f)", r->size(), x, z);
}

void WaypointsAddHere()
{
    TeleportStatus st = TeleportGetStatus();
    if (!st.in_site || !st.you_valid) {
        std::lock_guard<std::mutex> lock(g_mutex);
        Toast("Waypoint not placed: can't tell where you are.");
        return;
    }
    WaypointsAdd(st.you_x, st.you_z);
}

void WaypointsRemoveLast()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    auto* r = Route();
    if (!r || r->empty()) { Toast("No waypoints to remove."); return; }
    r->pop_back();
    Changed();
    char buf[64];
    snprintf(buf, sizeof buf, "Waypoint removed, %zu left", r->size());
    Toast(buf);
}

void WaypointsRemove(size_t index)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    auto* r = Route();
    if (!r || index >= r->size()) return;
    r->erase(r->begin() + index);
    Changed();
}

void WaypointsMove(size_t index, int delta)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    auto* r = Route();
    if (!r || index >= r->size()) return;
    long long to = (long long)index + delta;
    if (to < 0 || to >= (long long)r->size()) return;
    std::swap((*r)[index], (*r)[(size_t)to]);
    Changed();
}

void WaypointsClear()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    auto* r = Route();
    if (!r || r->empty()) return;
    r->clear();
    Changed();
    Toast("Waypoints cleared");
}

void WaypointsTab()
{
    WaypointsView v = WaypointsGet();
    TeleportStatus st = TeleportGetStatus();
    if (!v.known) {
        ImGui::TextDisabled("Waiting to see which map and save are loaded...");
        return;
    }
    if (!CameraReady())
        ImGui::TextColored(ImVec4(1, .8f, .3f, 1), "The hologram shows once you're playing on a site.");

    bool changed = false;
    changed |= ImGui::Checkbox("Show hologram", &S.show);
    ImGui::SameLine();
    if (ImGui::Checkbox("Loop back to the first", &S.loop)) {
        changed = true;
        std::lock_guard<std::mutex> lock(g_mutex);
        g_dirty = true;
    }

    char add[64], rem[64];
    snprintf(add, sizeof add, "Add at my position (%s)###add", KeyLabel(KEY_WAYPOINT));
    snprintf(rem, sizeof rem, "Remove last (Shift+%s)###remove", KeyLabel(KEY_WAYPOINT));
    if (ImGui::Button(add)) WaypointsAddHere();
    ImGui::SameLine();
    ImGui::BeginDisabled(v.points.empty());
    if (ImGui::Button(rem)) WaypointsRemoveLast();
    ImGui::SameLine();
    if (ImGui::Button("Clear all")) ImGui::OpenPopup("Clear waypoints?");
    ImGui::EndDisabled();
    if (ImGui::BeginPopupModal("Clear waypoints?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Remove all %zu waypoints on this map and save?", v.points.size());
        if (ImGui::Button("Clear")) { WaypointsClear(); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    ImGui::Text("%zu waypoint(s), route %.0f m", v.points.size(), v.length);
    if (v.points.empty()) {
        ImGui::TextDisabled("Press %s in game to drop a waypoint where you are,\nor right-click the mini-map (with this menu open).",
                            KeyLabel(KEY_WAYPOINT));
    } else {
        float row_h = ImGui::GetFrameHeightWithSpacing();
        float hgt = std::min<float>((float)v.points.size(), 8.f) * row_h + ImGui::GetStyle().WindowPadding.y * 2;
        if (ImGui::BeginChild("##wps", ImVec2(0, hgt), ImGuiChildFlags_Borders)) {
            for (size_t i = 0; i < v.points.size(); ++i) {
                const Waypoint& p = v.points[i];
                ImGui::PushID((int)i);
                ImGui::BeginDisabled(!st.on_foot);
                if (ImGui::SmallButton("Go")) TeleportTo(p.x, p.z);
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(i == 0);
                if (ImGui::ArrowButton("up", ImGuiDir_Up)) WaypointsMove(i, -1);
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(i + 1 == v.points.size());
                if (ImGui::ArrowButton("down", ImGuiDir_Down)) WaypointsMove(i, +1);
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::SmallButton("X")) WaypointsRemove(i);
                ImGui::SameLine();
                if (st.you_valid)
                    ImGui::Text("%2zu   X %.1f  Z %.1f   (%.0f m)", i + 1, p.x, p.z, std::hypot(p.x - st.you_x, p.z - st.you_z));
                else
                    ImGui::Text("%2zu   X %.1f  Z %.1f", i + 1, p.x, p.z);
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
    }

    if (ImGui::CollapsingHeader("Hologram look")) {
        ImGui::SetNextItemWidth(220);
        if (ImGui::ColorEdit3("Colour", S.colour, ImGuiColorEditFlags_NoInputs)) changed = true;
        ImGui::SetNextItemWidth(220);
        ImGui::SliderFloat("Width", &S.width, 0.2f, 4.f, "%.1f m");
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetNextItemWidth(220);
        ImGui::SliderFloat("Beam height", &S.beam, 0.f, 150.f, "%.0f m");
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::SetNextItemWidth(220);
        ImGui::SliderFloat("Draw distance", &S.distance, 50.f, 3000.f, "%.0f m", ImGuiSliderFlags_Logarithmic);
        changed |= ImGui::IsItemDeactivatedAfterEdit();
        changed |= ImGui::Checkbox("Flowing arrows", &S.chevrons);
        ImGui::SameLine();
        changed |= ImGui::Checkbox("Labels", &S.labels);
    }
    if (changed) SaveSettings();
}

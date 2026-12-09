#include "keys.h"
#include "loadermode.h"
#include "log.h"
#include "imgui.h"
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <string>

namespace {

struct Binding {
    const wchar_t* ini;
    const char* label;
    unsigned def;
    std::atomic<unsigned> vk;
};
Binding g_keys[KEY_COUNT] = {
    { L"menu", "Open / close the menu", VK_INSERT, {} },
    { L"menu_alt", "Open / close the menu (second key)", VK_F7, {} },
    { L"waypoint", "Place a waypoint (Shift: remove the last)", VK_F6, {} },
};
std::atomic<int> g_capturing{ -1 }; // the binding waiting for a key, or -1

std::wstring IniPath() { return ModFilePath(L"mod-menu-settings.ini"); }

void Save(int i)
{
    wchar_t buf[16];
    swprintf(buf, 16, L"%u", g_keys[i].vk.load());
    WritePrivateProfileStringW(L"keys", g_keys[i].ini, buf, IniPath().c_str());
}

void NameOf(unsigned vk, char* out, size_t n)
{
    if (!vk) { snprintf(out, n, "none"); return; }
    if (vk >= VK_F1 && vk <= VK_F24) { snprintf(out, n, "F%u", vk - VK_F1 + 1); return; }
    static const struct { unsigned vk; const char* name; } kNames[] = {
        { VK_INSERT, "Insert" }, { VK_DELETE, "Delete" }, { VK_HOME, "Home" }, { VK_END, "End" },
        { VK_PRIOR, "Page Up" }, { VK_NEXT, "Page Down" }, { VK_UP, "Up" }, { VK_DOWN, "Down" },
        { VK_LEFT, "Left" }, { VK_RIGHT, "Right" }, { VK_PAUSE, "Pause" }, { VK_SCROLL, "Scroll Lock" },
        { VK_TAB, "Tab" }, { VK_BACK, "Backspace" }, { VK_RETURN, "Enter" }, { VK_SPACE, "Space" },
    };
    for (auto& k : kNames)
        if (k.vk == vk) { snprintf(out, n, "%s", k.name); return; }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) { snprintf(out, n, "Num %u", vk - VK_NUMPAD0); return; }
    char name[64] = "";
    UINT sc = MapVirtualKeyA(vk, MAPVK_VK_TO_VSC);
    if (sc && GetKeyNameTextA((LONG)(sc << 16), name, sizeof name) > 0) snprintf(out, n, "%s", name);
    else snprintf(out, n, "key %u", vk);
}

thread_local char t_label[KEY_COUNT][32];

} // namespace

void KeysInit()
{
    // Under the Mod Loader its inspector has F6, so our waypoint key starts on F5 there.
    if (LoaderMode()) g_keys[KEY_WAYPOINT].def = VK_F5;
    for (int i = 0; i < KEY_COUNT; ++i) {
        unsigned v = GetPrivateProfileIntW(L"keys", g_keys[i].ini, g_keys[i].def, IniPath().c_str());
        g_keys[i].vk = v < 256 ? v : g_keys[i].def;
    }
    char a[32], b[32], c[32];
    NameOf(g_keys[KEY_MENU].vk, a, sizeof a);
    NameOf(g_keys[KEY_MENU_ALT].vk, b, sizeof b);
    NameOf(g_keys[KEY_WAYPOINT].vk, c, sizeof c);
    Log("keys: menu %s / %s, waypoint %s", a, b, c);
}

bool KeyIs(KeyAction a, unsigned vk) { return vk && g_keys[a].vk == vk; }

const char* KeyLabel(KeyAction a)
{
    NameOf(g_keys[a].vk, t_label[a], sizeof t_label[a]);
    return t_label[a];
}

bool KeysCapture(unsigned msg, unsigned long long wp)
{
    int i = g_capturing;
    if (i < 0) return false;
    if (msg == WM_KEYUP || msg == WM_SYSKEYUP || msg == WM_CHAR || msg == WM_SYSCHAR) return true; // eat the rest of it
    if (msg != WM_KEYDOWN && msg != WM_SYSKEYDOWN) return false;
    unsigned vk = (unsigned)wp;
    if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN) return true;
    if (vk != VK_ESCAPE) {
        g_keys[i].vk = vk;
        Save(i);
    }
    g_capturing = -1;
    return true;
}

void KeysUI()
{
    if (!ImGui::CollapsingHeader("Keys")) return;
    for (int i = 0; i < KEY_COUNT; ++i) {
        ImGui::PushID(i);
        bool waiting = g_capturing == i;
        char name[32];
        NameOf(g_keys[i].vk, name, sizeof name);
        if (ImGui::Button(waiting ? "press a key..." : name, ImVec2(130, 0))) g_capturing = waiting ? -1 : i;
        ImGui::SetItemTooltip("Click, then press the new key. Esc cancels.");
        ImGui::SameLine();
        if (ImGui::SmallButton("X")) { g_keys[i].vk = 0; Save(i); }
        ImGui::SetItemTooltip("No key for this.");
        ImGui::SameLine();
        if (ImGui::SmallButton("Reset")) { g_keys[i].vk = g_keys[i].def; Save(i); }
        ImGui::SameLine();
        ImGui::TextUnformatted(g_keys[i].label);
        ImGui::PopID();
    }
    if (g_keys[KEY_MENU].vk == 0 && g_keys[KEY_MENU_ALT].vk == 0)
        ImGui::TextColored(ImVec4(1, .6f, .3f, 1), "With no menu key you can't open the menu again: "
                                                   "delete [keys] in mod-menu-settings.ini to get them back.");
    if (LoaderMode())
        ImGui::TextDisabled("The Mod Loader uses F10 (spawner) and F6 (inspector): see mod_configs\\mod_loader.ini.");
}

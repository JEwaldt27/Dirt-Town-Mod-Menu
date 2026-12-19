#include "camera.h"
#include "log.h"
#include "sig.h"
#include <windows.h>
#include <MinHook.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>

namespace {

// The game's WorldToScreen(Camera*, const double pos[4], float w, float h, float out[2])
// (0x1407B5FE0 in 0.1.0): builds a view from the camera, projects, returns false when
// the point is behind the camera.
const char* kWorldToScreenSig =
    "57 56 53 48 81 EC ?? ?? ?? ?? C5 F8 11 B4 24 ?? ?? ?? ?? C5 F8 11 BC 24 ?? ?? ?? ?? "
    "C5 78 11 84 24 ?? ?? ?? ?? C5 78 11 8C 24 ?? ?? ?? ?? C5 78 11 94 24 ?? ?? ?? ?? "
    "C5 78 11 9C 24 ?? ?? ?? ?? C5 FE 6F 01 48 8D 5C 24 7F 48 89 CE";

// HUD prologue: push r15; mov eax, FRAME; ... call __chkstk; sub rsp, rax
const char* kHudPrologueSig = "41 57 B8 ?? ?? ?? ?? 41 56 41 55 41 54 55 57 56 53 E8 ?? ?? ?? ?? 48 29 C4";
// ...then: mov rbx, [rsp+ARG] (the client object)
const char* kHudClientSig = "48 8B 9C 24 ?? ?? ?? ??";
// Inside the HUD: test al, al; je; lea REG, [rbx+CAMERA]; ... cmp byte [rbx+..], 0
// (0.1.0 build 32f1c090b71d keeps it in rax, build 9b728dc85f75 in r12; CAMERA at +11)
const char* kHudCameraSigs[] = {
    "84 C0 0F 84 ?? ?? ?? ?? 48 8D 83 ?? ?? ?? ?? 48 89 84 24 ?? ?? ?? ?? 80 BB ?? ?? ?? ?? 00",
    "84 C0 0F 84 ?? ?? ?? ?? 4C 8D A3 ?? ?? ?? ?? 80 BB ?? ?? ?? ?? 00",
};

// The play loop constructing its client object (on its stack, rbx):
//   mov rcx, rbx; mov dword [rsp+..], 0; mov [rsp+..], rax; call CONSTRUCT; lea rcx, [rsp+..]; mov byte [rbx+..]
const char* kPlayClientSig =
    "48 89 D9 C7 84 24 ?? ?? ?? ?? 00 00 00 00 48 89 84 24 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8D 8C 24 ?? ?? ?? ?? C6 83";
// ...and soon after, setting up its camera: near 0.3 / far 2000 at CAMERA+0x30, then lea rax, [rbx+CAMERA]
const char* kPlayCameraSig = "48 B8 9A 99 99 3E 00 00 FA 44 48 89 83 ?? ?? ?? ?? 48 8D 83 ?? ?? ?? ??";

// 0.2.0 (5c25db8fe242): the play client is made on the heap by its own function, CREATE(void** out, ...):
//   mov edx, 0x20; mov rsi, rcx; mov ecx, SIZE; call alloc; xor edx, edx; mov r8d, SIZE; mov rbx, rax; mov rcx, rax; call
// (0x34 bytes into it), and further on sets the camera's near 0.3 / far 2000 at CAMERA+0x30 and
// vmovupd [rbx+CAMERA], ymm0. It has one caller, the play loop, and stores the client in *out.
const char* kPlayCreateSig =
    "BA 20 00 00 00 48 89 CE B9 ?? ?? ?? ?? E8 ?? ?? ?? ?? 31 D2 41 B8 ?? ?? ?? ?? 48 89 C3 48 89 C1 E8";
constexpr size_t kPlayCreateHead = 0x34;
const char* kPlayCameraSig2 = "48 B8 9A 99 99 3E 00 00 FA 44 48 C7 83 ?? ?? ?? ?? 00 00 00 00 48 89 83 ?? ?? ?? ??";

// 0.2.0: the game's per-frame scene render, RENDER(client+A, ?, client+B, Camera*, float, ...). The play
// loop calls it with its camera (client+0x36E20 in 25c710534b58) and the level editor with its own
// (client+0x34A00), so hooking it gives whichever camera the game is drawing with right now:
//   lea r9, [rbx+CAMERA]; lea r8, [rbx+..]; lea rcx, [rbx+..]; vcvtsi2ss xmm6, xmm6, [rbx+..];
//   vdivss xmm6, xmm6, [rip+..]; vmovss [rsp+0x20], xmm6; call RENDER
const char* kRenderCallSig =
    "4C 8D 8B ?? ?? ?? ?? 4C 8D 83 ?? ?? ?? ?? 48 8D 8B ?? ?? ?? ?? C5 CA 2A B3 ?? ?? ?? ?? "
    "C5 CA 5E 35 ?? ?? ?? ?? C5 FA 11 74 24 20 E8";
using RenderFn = uint64_t (*)(void*, void*, void*, void*, void*, void*, void*, void*, void*, void*, void*, void*,
                              void*, void*, void*, void*);
RenderFn g_orig_render = nullptr;
std::atomic<uint8_t*> g_render_cam{ nullptr };
std::atomic<ULONGLONG> g_render_ms{ 0 };

// Its stack arguments are passed on as they are; the extra ones are harmless reads of the caller's stack.
uint64_t HookedRender(void* a1, void* a2, void* a3, void* a4, void* a5, void* a6, void* a7, void* a8, void* a9,
                      void* a10, void* a11, void* a12, void* a13, void* a14, void* a15, void* a16)
{
    if (a4) {
        g_render_cam = (uint8_t*)a4;
        g_render_ms = GetTickCount64();
    }
    return g_orig_render(a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16);
}

using WorldToScreenFn = bool (*)(void* camera, const double* pos, float w, float h, float* out);
// All the HUD's arguments are integers or pointers (11 in one build, 13 in the next). We
// take 16 and pass them all on: the extra ones are harmless reads of the caller's stack.
using HudFn = uint64_t (*)(void*, void*, void*, void*, void*, void*, void*, void*, void*, void*, void*, void*, void*,
                           void*, void*, void*);

WorldToScreenFn g_w2s = nullptr;
HudFn g_orig_hud = nullptr;
uint32_t g_camera_off = 0;
std::atomic<uint8_t*> g_client{ nullptr };
std::atomic<ULONGLONG> g_last_hud_ms{ 0 };
int g_client_arg = 0; // which argument (1-based) is the client object

// The play loop's client: caught when the loop constructs it (the constructor is shared
// with the editor, so only the call from the play loop counts).
using ConstructFn = void* (*)(void* client);
ConstructFn g_orig_construct = nullptr;
void* g_play_return = nullptr;    // the constructor's return address in the play loop
std::atomic<uint8_t*> g_play_client{ nullptr };
uint32_t g_play_camera_off = 0;

void* HookedConstruct(void* client)
{
    if (__builtin_return_address(0) == g_play_return && client) {
        if (g_play_client.exchange((uint8_t*)client) != client) Log("camera: play client at %p", client);
    }
    return g_orig_construct(client);
}

using CreateFn = void* (*)(void** out, void* a2, void* a3, void* a4);
CreateFn g_orig_create = nullptr;

void* HookedCreate(void** out, void* a2, void* a3, void* a4)
{
    void* r = g_orig_create(out, a2, a3, a4);
    if (out && *out && g_play_client.exchange((uint8_t*)*out) != *out) Log("camera: play client at %p", *out);
    return r;
}

// The camera to use now: the editor's while the editor is drawing, else the play loop's.
uint8_t* LiveCamera()
{
    if (g_orig_render) { // the camera the game rendered with this frame (none while loading or in menus)
        uint8_t* c = g_render_cam;
        return c && GetTickCount64() - g_render_ms < 300 ? c : nullptr;
    }
    if (g_client && GetTickCount64() - g_last_hud_ms < 300) return g_client.load() + g_camera_off;
    if (uint8_t* c = g_play_client) return c + g_play_camera_off;
    return nullptr;
}

uint64_t HookedHud(void* a1, void* a2, void* a3, void* a4, void* a5, void* a6, void* a7, void* a8, void* a9,
                   void* a10, void* a11, void* a12, void* a13, void* a14, void* a15, void* a16)
{
    void* args[16] = { a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16 };
    if (void* client = args[g_client_arg - 1]) {
        g_client = (uint8_t*)client;
        g_last_hud_ms = GetTickCount64();
    }
    return g_orig_hud(a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16);
}

uint8_t* One(const char* what, const std::vector<uint8_t*>& hits)
{
    if (hits.size() == 1) return hits[0];
    Log("camera: %s matched %zu time(s), need 1", what, hits.size());
    return nullptr;
}

} // namespace

// 0.2.0 (25c710534b58 on): the scene render, which is handed the live camera.
bool RenderCameraInit()
{
    auto hits = SigFindAll(kRenderCallSig);
    if (hits.empty()) return false;
    uint8_t* fn = SigRel32(hits[0] + 44);
    for (uint8_t* h : hits)
        if (SigRel32(h + 44) != fn) {
            Log("camera: the scene render calls don't agree -- not used");
            return false;
        }
    if (!SigInCode(fn, 16) || memcmp(fn, "\x41\x57\xB8", 3)) {
        Log("camera: the scene render looks different -- not used");
        return false;
    }
    if (MH_CreateHook(fn, (void*)&HookedRender, (void**)&g_orig_render) != MH_OK || MH_EnableHook(fn) != MH_OK) {
        Log("camera: could not hook the scene render");
        g_orig_render = nullptr;
        return false;
    }
    Log("camera: scene render at exe+0x%llX (%zu call(s), play camera at client+0x%X)", SigRva(fn), hits.size(),
        SigU32(hits[0] + 3));
    return true;
}

// 0.2.0: the heap-made play client.
bool PlayCameraInit2()
{
    auto hits = SigFindAll(kPlayCreateSig);
    if (hits.size() != 1) return false;
    uint8_t* fn = hits[0] - kPlayCreateHead;
    if (memcmp(fn, "\x41\x57\x41\x56", 4) || SigU32(hits[0] + 9) != SigU32(hits[0] + 22)) {
        Log("camera: play client maker looks different");
        return false;
    }
    uint32_t size = SigU32(hits[0] + 9);
    uint8_t* cam = One("play camera", SigFindIn(kPlayCameraSig2, fn, fn + 0x3000));
    if (!cam) return false;
    uint32_t off = SigU32(cam + 24) - 0x30;
    char pat[48];
    snprintf(pat, sizeof pat, "C5 FD 11 83 %02X %02X %02X %02X", off & 0xFF, (off >> 8) & 0xFF, (off >> 16) & 0xFF,
             off >> 24);
    if (off + 0x40 > size || SigFindIn(pat, cam, cam + 0x100).empty()) {
        Log("camera: play camera layout looks different");
        return false;
    }
    g_play_camera_off = off;
    if (MH_CreateHook(fn, (void*)&HookedCreate, (void**)&g_orig_create) != MH_OK || MH_EnableHook(fn) != MH_OK) {
        Log("camera: could not hook the client maker");
        return false;
    }
    Log("camera: play client made at exe+0x%llX (0x%X bytes), camera at client+0x%X", SigRva(fn), size, off);
    return true;
}

// The play camera (the one that matters). False = not found.
bool PlayCameraInit()
{
    if (PlayCameraInit2()) return true;
    uint8_t* site = One("play client", SigFindAll(kPlayClientSig));
    if (!site) return false;
    uint8_t* cam = One("play camera", SigFindIn(kPlayCameraSig, site, site + 0x2000));
    if (!cam) return false;
    if (SigU32(cam + 13) != SigU32(cam + 20) + 0x30) {
        Log("camera: play camera layout looks different");
        return false;
    }
    uint8_t* construct = SigRel32(site + 23);
    g_play_return = site + 27;
    g_play_camera_off = SigU32(cam + 20);
    if (MH_CreateHook(construct, (void*)&HookedConstruct, (void**)&g_orig_construct) != MH_OK ||
        MH_EnableHook(construct) != MH_OK) {
        Log("camera: could not hook the client constructor");
        return false;
    }
    Log("camera: play client built at exe+0x%llX, camera at client+0x%X", SigRva(construct), g_play_camera_off);
    return true;
}

// The level editor's camera (optional).
bool EditorCameraInit();

bool CameraInit()
{
    uint8_t* w2s = One("world-to-screen", SigFindAll(kWorldToScreenSig));
    if (!w2s) return false;
    g_w2s = (WorldToScreenFn)w2s;
    if (RenderCameraInit()) {
        Log("camera: world-to-screen exe+0x%llX; following the camera the game renders with", SigRva(w2s));
        return true;
    }
    bool play = PlayCameraInit();
    bool editor = EditorCameraInit();
    Log("camera: world-to-screen exe+0x%llX; play camera %s, editor camera %s", SigRva(w2s), play ? "ok" : "MISSING",
        editor ? "ok" : "missing");
    return play || editor;
}

bool EditorCameraInit()
{
    std::vector<uint8_t*> cams;
    for (const char* s : kHudCameraSigs)
        for (uint8_t* p : SigFindAll(s)) cams.push_back(p);
    uint8_t* cam = One("HUD camera", cams);
    if (!cam) return false;
    // The HUD function: the nearest big-frame prologue before the camera load.
    auto pro = SigFindIn(kHudPrologueSig, cam > (uint8_t*)0x8000 ? cam - 0x8000 : cam, cam);
    if (pro.empty()) {
        Log("camera: HUD function start not found");
        return false;
    }
    uint8_t* hud = pro.back();
    // The client object is loaded into rbx from [rsp+ARG]: work out which argument that is.
    uint8_t* cl = One("HUD client load", SigFindIn(kHudClientSig, hud + 25, hud + 0x100));
    if (!cl) return false;
    uint32_t frame = SigU32(hud + 3), disp = SigU32(cl + 4);
    // On entry, argument n (n >= 5) is at entry rsp + 8n; here rsp = entry - 0x40 (8 pushes) - frame.
    long long from_entry = (long long)disp - frame - 0x40;
    if (from_entry % 8 != 0 || from_entry / 8 < 5 || from_entry / 8 > 16) {
        Log("camera: HUD client argument looks wrong (rsp+0x%X, frame 0x%X)", disp, frame);
        return false;
    }
    g_client_arg = (int)(from_entry / 8);
    g_camera_off = SigU32(cam + 11);
    if (MH_CreateHook(hud, (void*)&HookedHud, (void**)&g_orig_hud) != MH_OK || MH_EnableHook(hud) != MH_OK) {
        Log("camera: could not hook the HUD");
        return false;
    }
    Log("camera: editor frame exe+0x%llX (client = argument %d), camera at client+0x%X", SigRva(hud), g_client_arg,
        g_camera_off);
    return true;
}

bool CameraReady()
{
    return g_w2s && LiveCamera();
}

bool CameraProject(double x, double y, double z, float w, float h, float& sx, float& sy)
{
    if (!CameraReady()) return false;
    alignas(32) double pos[4] = { x, y, z, 0 };
    alignas(8) float out[2] = { 0, 0 };
    uint8_t* cam = LiveCamera();
    if (!cam || !g_w2s(cam, pos, w, h, out)) return false;
    if (!std::isfinite(out[0]) || !std::isfinite(out[1])) return false;
    sx = out[0];
    sy = out[1];
    return true;
}

bool CameraPosition(double& x, double& y, double& z)
{
    if (!CameraReady()) return false;
    const double* p = (const double*)LiveCamera();
    x = p[0], y = p[1], z = p[2];
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
}

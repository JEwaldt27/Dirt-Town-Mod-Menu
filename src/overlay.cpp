// D3D12 overlay. The game renders through SDL3's GPU API on Direct3D 12.
// We hook IDXGISwapChain::Present / Present1 to draw our own Dear ImGui on top, and
// ID3D12CommandQueue::ExecuteCommandLists to learn which queue the game presents with.
#include "keys.h"
#include "overlay.h"
#include "log.h"
#include "menu.h"
#include "waypoints.h"

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <MinHook.h>
#include <atomic>
#include <vector>

#include "imgui.h"
#include "imgui_impl_dx12.h"
#include "imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {

using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using Present1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
using ResizeBuffersFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using ResizeBuffers1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain3*, UINT, UINT, UINT, DXGI_FORMAT, UINT,
                                                      const UINT*, IUnknown* const*);
using ExecuteCommandListsFn = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);

PresentFn o_Present;
Present1Fn o_Present1;
ResizeBuffersFn o_ResizeBuffers;
ResizeBuffers1Fn o_ResizeBuffers1;
ExecuteCommandListsFn o_ExecuteCommandLists;

std::atomic<ID3D12CommandQueue*> g_queue{ nullptr };

// ---- render resources ---------------------------------------------------------
struct FrameCtx {
    ID3D12CommandAllocator* allocator = nullptr;
    UINT64 fence_value = 0;
};

bool g_ready = false;
bool g_failed = false;
HWND g_hwnd = nullptr;
WNDPROC g_orig_wndproc = nullptr;
ID3D12Device* g_device = nullptr;
ID3D12DescriptorHeap* g_rtv_heap = nullptr;
ID3D12DescriptorHeap* g_srv_heap = nullptr;
ID3D12GraphicsCommandList* g_cmd = nullptr;
ID3D12Fence* g_fence = nullptr;
HANDLE g_fence_event = nullptr;
UINT64 g_fence_last = 0;
std::vector<FrameCtx> g_frames;
DXGI_FORMAT g_rtv_format = DXGI_FORMAT_UNKNOWN;

// Simple linear SRV allocator for the ImGui backend (fonts/textures).
constexpr UINT kSrvCount = 64;
UINT g_srv_inc = 0;
std::vector<bool> g_srv_used(kSrvCount, false);

void SrvAlloc(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* cpu, D3D12_GPU_DESCRIPTOR_HANDLE* gpu)
{
    for (UINT i = 0; i < kSrvCount; ++i) {
        if (g_srv_used[i]) continue;
        g_srv_used[i] = true;
        cpu->ptr = g_srv_heap->GetCPUDescriptorHandleForHeapStart().ptr + (SIZE_T)i * g_srv_inc;
        gpu->ptr = g_srv_heap->GetGPUDescriptorHandleForHeapStart().ptr + (UINT64)i * g_srv_inc;
        return;
    }
    Log("overlay: out of SRV descriptors");
    cpu->ptr = 0;
    gpu->ptr = 0;
}

void SrvFree(ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE cpu, D3D12_GPU_DESCRIPTOR_HANDLE)
{
    UINT i = (UINT)((cpu.ptr - g_srv_heap->GetCPUDescriptorHandleForHeapStart().ptr) / g_srv_inc);
    if (i < kSrvCount) g_srv_used[i] = false;
}

// Normalise to a format an RTV can use (swapchain buffers can't be sRGB, views can).
DXGI_FORMAT RtvFormatFor(DXGI_FORMAT f)
{
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
    default: return f;
    }
}

void WaitGpuIdle()
{
    if (!g_fence || !g_queue) return;
    UINT64 v = ++g_fence_last;
    g_queue.load()->Signal(g_fence, v);
    if (g_fence->GetCompletedValue() < v) {
        g_fence->SetEventOnCompletion(v, g_fence_event);
        WaitForSingleObject(g_fence_event, 2000);
    }
}

// ---- input --------------------------------------------------------------------

bool IsInputMessage(UINT msg)
{
    return (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || (msg >= WM_KEYFIRST && msg <= WM_KEYLAST) ||
           msg == WM_INPUT;
}

LRESULT CALLBACK HookedWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (KeysCapture(msg, wp)) return 0; // a key being bound in the menu's Keys section
    if (msg == WM_KEYDOWN && !(lp & (1 << 30)) && (KeyIs(KEY_MENU, (unsigned)wp) || KeyIs(KEY_MENU_ALT, (unsigned)wp))) {
        MenuToggle();
        return 0;
    }
    // Waypoint key (F6, or F5 under the Mod Loader): one where you are; with Shift: remove the last.
    if (msg == WM_KEYDOWN && !(lp & (1 << 30)) && KeyIs(KEY_WAYPOINT, (unsigned)wp)) {
        if (GetKeyState(VK_SHIFT) & 0x8000)
            WaypointsRemoveLast();
        else
            WaypointsAddHere();
        return 0;
    }
    if (MenuIsOpen()) {
        ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp);
        if (msg == WM_INPUT) return DefWindowProcW(hwnd, msg, wp, lp); // swallow raw mouse/keys
        if (IsInputMessage(msg)) return 0;
    }
    return CallWindowProcW(g_orig_wndproc, hwnd, msg, wp, lp);
}

// ---- setup --------------------------------------------------------------------

bool InitRenderer(IDXGISwapChain* sc)
{
    DXGI_SWAP_CHAIN_DESC desc;
    if (FAILED(sc->GetDesc(&desc))) return false;
    if (FAILED(sc->GetDevice(IID_PPV_ARGS(&g_device)))) return false;

    g_hwnd = desc.OutputWindow;
    g_rtv_format = RtvFormatFor(desc.BufferDesc.Format);
    UINT count = desc.BufferCount;
    Log("overlay: swapchain %ux%u, %u buffers, format %d, window %p", desc.BufferDesc.Width,
        desc.BufferDesc.Height, count, (int)desc.BufferDesc.Format, (void*)g_hwnd);

    D3D12_DESCRIPTOR_HEAP_DESC hd = {};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.NumDescriptors = 1;
    if (FAILED(g_device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_rtv_heap)))) return false;

    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = kSrvCount;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(g_device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g_srv_heap)))) return false;
    g_srv_inc = g_device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    g_frames.resize(count);
    for (auto& f : g_frames)
        if (FAILED(g_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.allocator))))
            return false;
    if (FAILED(g_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g_frames[0].allocator, nullptr,
                                           IID_PPV_ARGS(&g_cmd))))
        return false;
    g_cmd->Close();
    if (FAILED(g_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_fence)))) return false;
    g_fence_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    MenuSetupStyle(ImGui_ImplWin32_GetDpiScaleForHwnd(g_hwnd));

    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX12_InitInfo ii;
    ii.Device = g_device;
    ii.CommandQueue = g_queue;
    ii.NumFramesInFlight = (int)count;
    ii.RTVFormat = g_rtv_format;
    ii.DSVFormat = DXGI_FORMAT_UNKNOWN;
    ii.SrvDescriptorHeap = g_srv_heap;
    ii.SrvDescriptorAllocFn = SrvAlloc;
    ii.SrvDescriptorFreeFn = SrvFree;
    if (!ImGui_ImplDX12_Init(&ii)) return false;

    g_orig_wndproc = (WNDPROC)SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)HookedWndProc);
    Log("overlay: ready (press Insert or F7 in game)");
    return true;
}

void RenderOverlay(IDXGISwapChain* sc)
{
    if (g_failed || !g_queue) return;
    if (!g_ready) {
        if (!InitRenderer(sc)) {
            Log("overlay: init failed, overlay disabled (money hooks still work)");
            g_failed = true;
            return;
        }
        g_ready = true;
    }

    IDXGISwapChain3* sc3 = nullptr;
    if (FAILED(sc->QueryInterface(IID_PPV_ARGS(&sc3)))) return;
    UINT idx = sc3->GetCurrentBackBufferIndex();
    sc3->Release();
    if (idx >= g_frames.size()) return;

    if (MenuIsOpen()) ClipCursor(nullptr); // let the cursor move while the menu is up
    ImGui::GetIO().MouseDrawCursor = MenuIsOpen();

    ImGui_ImplDX12_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    MenuDraw();
    ImGui::Render();

    ImDrawData* dd = ImGui::GetDrawData();
    if (!dd || dd->CmdListsCount == 0) return; // nothing visible: skip GPU work entirely

    FrameCtx& fr = g_frames[idx];
    if (g_fence->GetCompletedValue() < fr.fence_value) {
        g_fence->SetEventOnCompletion(fr.fence_value, g_fence_event);
        WaitForSingleObject(g_fence_event, 1000);
    }

    ID3D12Resource* back = nullptr;
    if (FAILED(sc->GetBuffer(idx, IID_PPV_ARGS(&back)))) return;

    D3D12_CPU_DESCRIPTOR_HANDLE rtv = g_rtv_heap->GetCPUDescriptorHandleForHeapStart();
    D3D12_RENDER_TARGET_VIEW_DESC rvd = {};
    rvd.Format = g_rtv_format;
    rvd.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    g_device->CreateRenderTargetView(back, &rvd, rtv);

    fr.allocator->Reset();
    g_cmd->Reset(fr.allocator, nullptr);

    D3D12_RESOURCE_BARRIER b = {};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = back;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
    g_cmd->ResourceBarrier(1, &b);

    g_cmd->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    g_cmd->SetDescriptorHeaps(1, &g_srv_heap);
    ImGui_ImplDX12_RenderDrawData(dd, g_cmd);

    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
    g_cmd->ResourceBarrier(1, &b);
    g_cmd->Close();

    ID3D12CommandList* lists[] = { g_cmd };
    o_ExecuteCommandLists(g_queue, 1, lists); // call the original: don't re-enter our hook
    fr.fence_value = ++g_fence_last;
    g_queue.load()->Signal(g_fence, fr.fence_value);
    back->Release();
}

// ---- hooks --------------------------------------------------------------------

void STDMETHODCALLTYPE HkExecuteCommandLists(ID3D12CommandQueue* q, UINT n, ID3D12CommandList* const* lists)
{
    if (!g_queue) {
        D3D12_COMMAND_QUEUE_DESC d = q->GetDesc();
        if (d.Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
            q->AddRef();
            g_queue = q;
            Log("overlay: captured the game's direct queue %p", (void*)q);
        }
    }
    o_ExecuteCommandLists(q, n, lists);
}

HRESULT STDMETHODCALLTYPE HkPresent(IDXGISwapChain* sc, UINT sync, UINT flags)
{
    if (!(flags & DXGI_PRESENT_TEST)) RenderOverlay(sc);
    return o_Present(sc, sync, flags);
}

HRESULT STDMETHODCALLTYPE HkPresent1(IDXGISwapChain1* sc, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* p)
{
    if (!(flags & DXGI_PRESENT_TEST)) RenderOverlay(sc);
    return o_Present1(sc, sync, flags, p);
}

void OnResize(UINT count)
{
    if (!g_ready) return;
    WaitGpuIdle();
    if (count != 0 && count != g_frames.size()) {
        // Rare: buffer count changed. Rebuild frame contexts.
        for (auto& f : g_frames) f.allocator->Release();
        g_frames.assign(count, FrameCtx{});
        for (auto& f : g_frames)
            g_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.allocator));
    }
}

HRESULT STDMETHODCALLTYPE HkResizeBuffers(IDXGISwapChain* sc, UINT count, UINT w, UINT h, DXGI_FORMAT fmt, UINT fl)
{
    OnResize(count);
    if (fmt != DXGI_FORMAT_UNKNOWN) g_rtv_format = RtvFormatFor(fmt);
    return o_ResizeBuffers(sc, count, w, h, fmt, fl);
}

HRESULT STDMETHODCALLTYPE HkResizeBuffers1(IDXGISwapChain3* sc, UINT count, UINT w, UINT h, DXGI_FORMAT fmt,
                                           UINT fl, const UINT* mask, IUnknown* const* queues)
{
    OnResize(count);
    if (fmt != DXGI_FORMAT_UNKNOWN) g_rtv_format = RtvFormatFor(fmt);
    return o_ResizeBuffers1(sc, count, w, h, fmt, fl, mask, queues);
}

template <class T> bool Hook(void* target, void* detour, T* orig, const char* name)
{
    if (MH_CreateHook(target, detour, (void**)orig) != MH_OK || MH_EnableHook(target) != MH_OK) {
        Log("overlay: could not hook %s", name);
        return false;
    }
    return true;
}

} // namespace

// Build a throwaway device + swapchain just to read the vtables, then hook the functions.
bool OverlayInit()
{
    HMODULE d3d12 = LoadLibraryW(L"d3d12.dll");
    HMODULE dxgi = LoadLibraryW(L"dxgi.dll");
    if (!d3d12 || !dxgi) { Log("overlay: d3d12/dxgi not available"); return false; }
    auto pCreateDevice = (PFN_D3D12_CREATE_DEVICE)GetProcAddress(d3d12, "D3D12CreateDevice");
    auto pCreateFactory = (HRESULT(WINAPI*)(REFIID, void**))GetProcAddress(dxgi, "CreateDXGIFactory1");
    if (!pCreateDevice || !pCreateFactory) return false;

    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"DirtTownModMenuDummy";
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr,
                                wc.hInstance, nullptr);

    bool ok = false;
    ID3D12Device* dev = nullptr;
    ID3D12CommandQueue* q = nullptr;
    IDXGIFactory2* fac = nullptr;
    IDXGISwapChain1* sc = nullptr;
    do {
        if (FAILED(pCreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)))) break;
        D3D12_COMMAND_QUEUE_DESC qd = {};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        if (FAILED(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)))) break;
        if (FAILED(pCreateFactory(IID_PPV_ARGS(&fac)))) break;
        DXGI_SWAP_CHAIN_DESC1 sd = {};
        sd.Width = 64;
        sd.Height = 64;
        sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        if (FAILED(fac->CreateSwapChainForHwnd(q, hwnd, &sd, nullptr, nullptr, &sc))) break;

        void** sc_vt = *(void***)sc;
        void** q_vt = *(void***)q;
        // vtable slots: IDXGISwapChain::Present 8, ResizeBuffers 13,
        // IDXGISwapChain1::Present1 22, IDXGISwapChain3::ResizeBuffers1 39,
        // ID3D12CommandQueue::ExecuteCommandLists 10
        ok = Hook(q_vt[10], (void*)HkExecuteCommandLists, &o_ExecuteCommandLists, "ExecuteCommandLists") &&
             Hook(sc_vt[8], (void*)HkPresent, &o_Present, "Present") &&
             Hook(sc_vt[22], (void*)HkPresent1, &o_Present1, "Present1") &&
             Hook(sc_vt[13], (void*)HkResizeBuffers, &o_ResizeBuffers, "ResizeBuffers") &&
             Hook(sc_vt[39], (void*)HkResizeBuffers1, &o_ResizeBuffers1, "ResizeBuffers1");
    } while (false);

    if (sc) sc->Release();
    if (fac) fac->Release();
    if (q) q->Release();
    if (dev) dev->Release();
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    Log(ok ? "overlay: D3D12 hooks installed" : "overlay: failed to install D3D12 hooks");
    return ok;
}

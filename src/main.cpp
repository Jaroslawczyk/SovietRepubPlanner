// dinput8.dll proxy: loads with the game, hooks IDXGISwapChain::Present and draws the ImGui panel.
#include <mutex>
#include <cfloat>
#include "common.h"
#include <d3d11.h>
#include <wincodec.h>
#include <vector>
#include <cstdarg>
#include <cstdio>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include "imgui_internal.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

// ---------- helpers ----------
std::wstring GameDir() {
    wchar_t buf[MAX_PATH]; GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring s = buf;
    return s.substr(0, s.find_last_of(L"\\/") + 1);
}
std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}
static bool g_logStarted = false;
void Log(const char* fmt, ...) {
    static std::mutex mx; std::lock_guard<std::mutex> lock(mx);   // the planner thread logs too
    FILE* f = _wfopen((GameDir() + L"DistrictPlanner.log").c_str(), g_logStarted ? L"a" : L"w");
    g_logStarted = true;
    if (!f) return;
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a);
    fputc('\n', f); fclose(f);
}

// ---------- dinput8 proxy ----------
typedef HRESULT(WINAPI* DI8Create_t)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
extern "C" HRESULT WINAPI DirectInput8Create(HINSTANCE inst, DWORD ver, REFIID riid, LPVOID* out, LPUNKNOWN outer) {
    static DI8Create_t real = nullptr;
    if (!real) {
        wchar_t path[MAX_PATH]; GetSystemDirectoryW(path, MAX_PATH);
        HMODULE h = LoadLibraryW((std::wstring(path) + L"\\dinput8.dll").c_str());
        if (h) real = (DI8Create_t)GetProcAddress(h, "DirectInput8Create");
    }
    return real ? real(inst, ver, riid, out, outer) : E_FAIL;
}

// ---------- overlay ----------
typedef HRESULT(STDMETHODCALLTYPE* Present_t)(IDXGISwapChain*, UINT, UINT);
static Present_t o_Present = nullptr;
static bool g_init = false, g_failed = false;
static IDXGISwapChain* g_sc = nullptr;
static ID3D11Device* g_dev = nullptr;
static ID3D11DeviceContext* g_ctx = nullptr;
static HWND g_hwnd = nullptr;
static std::string g_iniPath;

// Game icons: PNG decoded with WIC into a shader resource view. Called from the UI (render thread).
void* LoadIconTexture(const std::wstring& path) {
    if (!g_dev || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return nullptr;
    static IWICImagingFactory* wic = nullptr;
    if (!wic) {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) { wic = nullptr; return nullptr; }
    }
    IWICBitmapDecoder* dec = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* cv = nullptr;
    void* result = nullptr;
    if (SUCCEEDED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &fr)) && SUCCEEDED(wic->CreateFormatConverter(&cv)) &&
        SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        UINT w = 0, h = 0; cv->GetSize(&w, &h);
        std::vector<BYTE> px((size_t)w * h * 4);
        if (w && h && SUCCEEDED(cv->CopyPixels(nullptr, w * 4, (UINT)px.size(), px.data()))) {
            D3D11_TEXTURE2D_DESC td{}; td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            D3D11_SUBRESOURCE_DATA sd{ px.data(), w * 4, 0 };
            ID3D11Texture2D* tex = nullptr; ID3D11ShaderResourceView* srv = nullptr;
            if (SUCCEEDED(g_dev->CreateTexture2D(&td, &sd, &tex)) && SUCCEEDED(g_dev->CreateShaderResourceView(tex, nullptr, &srv))) result = srv;
            if (tex) tex->Release();
        }
    }
    if (cv) cv->Release(); if (fr) fr->Release(); if (dec) dec->Release();
    return result;
}

// A DDS picture (DXT1 / DXT3 / DXT5, the game's vehicle previews): the top mip level as a BC texture; else PNG via WIC.
void* LoadDdsTexture(const std::wstring& path) {
    if (!g_dev) return nullptr;
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) { std::wstring png = path.substr(0, path.size() - 4) + L".png"; return LoadIconTexture(png); }
    std::vector<BYTE> d; BYTE buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) d.insert(d.end(), buf, buf + n);
    fclose(f);
    if (d.size() < 128 || memcmp(d.data(), "DDS ", 4)) return nullptr;
    UINT h = *(UINT*)(d.data() + 12), w = *(UINT*)(d.data() + 16); char cc[5] = {}; memcpy(cc, d.data() + 84, 4);
    DXGI_FORMAT fmt; UINT bb;
    if (!strcmp(cc, "DXT1")) { fmt = DXGI_FORMAT_BC1_UNORM; bb = 8; } else if (!strcmp(cc, "DXT3")) { fmt = DXGI_FORMAT_BC2_UNORM; bb = 16; }
    else if (!strcmp(cc, "DXT5")) { fmt = DXGI_FORMAT_BC3_UNORM; bb = 16; } else return nullptr;
    UINT bw = std::max(1u, (w + 3) / 4), bh = std::max(1u, (h + 3) / 4);
    if (d.size() < 128 + (size_t)bw * bh * bb || !w || !h) return nullptr;
    D3D11_TEXTURE2D_DESC td{}; td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1; td.Format = fmt;
    td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd{ d.data() + 128, bw * bb, 0 };
    ID3D11Texture2D* tex = nullptr; ID3D11ShaderResourceView* srv = nullptr; void* result = nullptr;
    if (SUCCEEDED(g_dev->CreateTexture2D(&td, &sd, &tex)) && SUCCEEDED(g_dev->CreateShaderResourceView(tex, nullptr, &srv))) result = srv;
    if (tex) tex->Release();
    return result;
}

// Input reaches ImGui through a WH_GETMESSAGE hook instead of subclassing the window: the game re-installs
// its own window procedure during start-up, and a subclass set before that ends up in an endless call loop.
static HHOOK g_msgHook = nullptr;
static LRESULT CALLBACK GetMsgProc(int code, WPARAM wp, LPARAM lp) {
    MSG* m = (MSG*)lp;
    if (code == HC_ACTION && wp == PM_REMOVE && m && m->hwnd == g_hwnd && ImGui::GetCurrentContext()) {
        UINT msg = m->message;
        ImGuiIO& io = ImGui::GetIO();
        bool anyMouse = msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST;
        bool wheel = msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL;
        if (!anyMouse || wheel) ImGui_ImplWin32_WndProcHandler(m->hwnd, msg, m->wParam, m->lParam);
        // The game does not translate key presses into WM_CHAR (typing into a field did nothing): while a text field
        // is active and no WM_CHAR has ever come, the character of the key is made here.
        static bool sawChar = false;
        if (msg == WM_CHAR) sawChar = true;
        if (msg == WM_KEYDOWN && io.WantTextInput && !sawChar) {
            BYTE ks[256]; wchar_t buf[4];
            if (GetKeyboardState(ks)) {
                int n = ToUnicode((UINT)m->wParam, (UINT)((m->lParam >> 16) & 0xff), ks, buf, 4, 0);
                for (int i = 0; i < n; ++i) if (buf[i] >= 32) io.AddInputCharacterUTF16(buf[i]);
            }
        }
        bool mouseMsg = anyMouse && msg != WM_MOUSEMOVE;
        bool buttonMsg = mouseMsg && msg != WM_MOUSEWHEEL && msg != WM_MOUSEHWHEEL;
        bool keyMsg = msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_CHAR;
        if ((mouseMsg && io.WantCaptureMouse) || (buttonMsg && ui::WantsGameMouse()) || (keyMsg && io.WantTextInput))
            m->message = WM_NULL;      // the game does not see this message
    }
    return CallNextHookEx(g_msgHook, code, wp, lp);
}

static bool InitOverlay(IDXGISwapChain* sc) {
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&g_dev))) return false;
    g_dev->GetImmediateContext(&g_ctx);
    DXGI_SWAP_CHAIN_DESC d{}; sc->GetDesc(&d);
    g_hwnd = d.OutputWindow; g_sc = sc;
    Log("overlay: swapchain %p, window %p, %ux%u", sc, g_hwnd, d.BufferDesc.Width, d.BufferDesc.Height);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    g_iniPath = WideToUtf8(GameDir() + L"DistrictPlanner.ini");
    io.IniFilename = g_iniPath.c_str();
    ui::ApplyStyle();
    wchar_t win[MAX_PATH]; GetWindowsDirectoryW(win, MAX_PATH);
    std::string font = WideToUtf8(std::wstring(win) + L"\\Fonts\\segoeui.ttf");
    if (GetFileAttributesW((std::wstring(win) + L"\\Fonts\\segoeui.ttf").c_str()) == INVALID_FILE_ATTRIBUTES ||
        !io.Fonts->AddFontFromFileTTF(font.c_str(), 19.0f, nullptr, io.Fonts->GetGlyphRangesCyrillic()))
        io.Fonts->AddFontDefault();

    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_dev, g_ctx);
    g_msgHook = SetWindowsHookExW(WH_GETMESSAGE, GetMsgProc, nullptr, GetWindowThreadProcessId(g_hwnd, nullptr));
    Log("message hook %p", g_msgHook);
    return true;
}

static bool g_inFrame = false;
static void FrameImpl(IDXGISwapChain* sc) {
    if (g_failed) return;
    // The game also presents from helper threads with a tiny stack (loading screen); ImGui must not run there.
    ULONG_PTR lo = 0, hi = 0;
    GetCurrentThreadStackLimits(&lo, &hi);
    static DWORD lastTid = 0; static int logged = 0;
    DWORD tid = GetCurrentThreadId();
    size_t freeStack = (size_t)((ULONG_PTR)&lo - lo);
    if ((tid != lastTid || freeStack < 96 * 1024) && logged < 12) {
        ++logged;
        Log("present on thread %lu, stack %u KB, free %u KB", tid, (unsigned)((hi - lo) / 1024), (unsigned)(freeStack / 1024));
    }
    lastTid = tid;
    if (freeStack < 96 * 1024) return;
    if (g_inFrame) { if (logged < 12) { ++logged; Log("re-entrant Present, skipped"); } return; }
    struct Guard { Guard() { g_inFrame = true; } ~Guard() { g_inFrame = false; } } guard;
    if (!g_init) {
        bool ok = false;
        if (!DIAG_GUARD("overlay.init", ok = InitOverlay(sc)) || !ok) { g_failed = true; Log("overlay: init failed"); return; }
        g_init = true;
    }
    if (sc != g_sc) return;

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    {   // Poll the mouse directly: the game does not always pump button messages through its queue.
        ImGuiIO& mio = ImGui::GetIO();
        bool active = GetForegroundWindow() == g_hwnd;
        POINT pt;
        eng::g_gameGuiHidden = eng::GameGuiHiddenNow();
        if (eng::g_gameGuiHidden) active = false;      // hidden with the game's interface: our windows take no mouse
        if (active && GetCursorPos(&pt) && ScreenToClient(g_hwnd, &pt)) mio.AddMousePosEvent((float)pt.x, (float)pt.y);
        else if (eng::g_gameGuiHidden) mio.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        static const int vk[3] = { VK_LBUTTON, VK_RBUTTON, VK_MBUTTON };
        static bool down[3] = {};
        bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
        for (int b = 0; b < 3; ++b) {
            int key = (swapped && b < 2) ? vk[1 - b] : vk[b];
            bool d = active && (GetAsyncKeyState(key) & 0x8000) != 0;
            if (d != down[b]) { down[b] = d; mio.AddMouseButtonEvent(b, d); }
        }
    }
    {   float w = eng::TakeWheel(); if (w != 0) ImGui::GetIO().AddMouseWheelEvent(0, w); ++eng::g_frame; }
    ImGui::NewFrame();
    DIAG_GUARD("eng.BeginFrame", eng::BeginFrame());
    {   // a fault inside the panel must not leave ImGui with open windows: restore its stacks and go on
        ImGuiErrorRecoveryState es; ImGui::ErrorRecoveryStoreState(&es);
        if (!DIAG_GUARD("ui.Draw", ui::Draw())) ImGui::ErrorRecoveryTryToRecoverState(&es);
    }
    ImGuiIO& io = ImGui::GetIO();
    eng::g_blockMouseButtons = io.WantCaptureMouse || ui::WantsGameMouse();
    eng::g_blockMouseMove = io.WantCaptureMouse;
    eng::g_hideMouse = false;   // reporting an off-screen cursor made the game edge-scroll the camera
    // over a mod window our own cursor is drawn - also while a brush / outline pick is on (user, 2026-11-29: with the
    // brush active the cursor vanished over the card and buttons had to be clicked blind)
    io.MouseDrawCursor = ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) || (io.WantCaptureMouse && !ui::WantsGameMouse());
    eng::g_blockKeys = io.WantTextInput;
    ImGui::Render();
    DIAG_GUARD("eng.LevelTick", eng::LevelTick());

    ID3D11Texture2D* bb = nullptr;
    if (FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb))) return;
    ID3D11RenderTargetView* rtv = nullptr;
    g_dev->CreateRenderTargetView(bb, nullptr, &rtv);
    bb->Release();
    if (!rtv) return;
    ID3D11RenderTargetView* oldRtv = nullptr; ID3D11DepthStencilView* oldDsv = nullptr;
    g_ctx->OMGetRenderTargets(1, &oldRtv, &oldDsv);
    g_ctx->OMSetRenderTargets(1, &rtv, nullptr);
    if (!eng::g_gameGuiHidden) ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_ctx->OMSetRenderTargets(1, &oldRtv, oldDsv);
    if (oldRtv) oldRtv->Release();
    if (oldDsv) oldDsv->Release();
    rtv->Release();
}

static void Frame(IDXGISwapChain* sc) {
    DIAG_GUARD("frame", FrameImpl(sc));
    g_inFrame = false;
    diag::Tick();
}

static HRESULT STDMETHODCALLTYPE HookPresent(IDXGISwapChain* sc, UINT sync, UINT flags) {
    if (!(flags & DXGI_PRESENT_TEST)) Frame(sc);
    return o_Present(sc, sync, flags);
}

static void InitThreadImpl();
static DWORD WINAPI InitThread(LPVOID) { DIAG_GUARD("init.thread", InitThreadImpl()); return 0; }
static void InitThreadImpl() {
    DIAG_GUARD("catalog.Load", catalog::Load());
    // Hooking Present before the game (and the Steam overlay) has set up its own swap chain makes the game
    // crash at start-up, so wait until the engine is running and then give it a few more seconds.
    for (int i = 0; i < 600 && !eng::CameraSeen(); ++i) Sleep(100);
    Sleep(5000);
    // A throwaway swap chain gives us the IDXGISwapChain vtable shared with the game's swap chain.
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"DistrictPlannerDummy";
    RegisterClassExW(&wc);
    HWND w = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPED, 0, 0, 16, 16, nullptr, nullptr, wc.hInstance, nullptr);
    for (int attempt = 0; attempt < 20; ++attempt) {
        DXGI_SWAP_CHAIN_DESC sd{};
        sd.BufferCount = 1; sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.OutputWindow = w;
        sd.SampleDesc.Count = 1; sd.Windowed = TRUE;
        IDXGISwapChain* sc = nullptr; ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr;
        HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                                   D3D11_SDK_VERSION, &sd, &sc, &dev, nullptr, &ctx);
        if (SUCCEEDED(hr) && sc) {
            void** vt = *(void***)sc;
            DWORD old;
            if (VirtualProtect(&vt[8], sizeof(void*), PAGE_READWRITE, &old)) {
                o_Present = (Present_t)vt[8];
                vt[8] = (void*)HookPresent;
                VirtualProtect(&vt[8], sizeof(void*), old, &old);
                Log("Present hooked (original %p)", o_Present);
            }
            sc->Release(); ctx->Release(); dev->Release();
            break;
        }
        Log("dummy swap chain failed: 0x%08X", (unsigned)hr);
        Sleep(500);
    }
    DestroyWindow(w);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring name = exe; name = name.substr(name.find_last_of(L"\\/") + 1);
        if (_wcsicmp(name.c_str(), L"SOVIET64.exe") != 0) return TRUE;   // act as a plain proxy elsewhere
        Log("DistrictPlanner loaded into %ls", name.c_str());
        diag::Install();
        eng::InstallIatHooks();
        CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
    }
    return TRUE;
}

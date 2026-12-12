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
// The game takes the keyboard in DirectInput exclusive mode: Windows then gets neither the Win key nor Alt+Tab (user,
// 2026-11-29: "cannot switch to another window"). The keyboard device is asked for non-exclusive mode instead (still
// foreground only); the game reads the same key states. IDirectInput8::CreateDevice is slot 3,
// IDirectInputDevice8::SetCooperativeLevel slot 13; the vtables are shared by all objects of a class.
static const GUID kSysKeyboard = { 0x6F1D2B61, 0xD5A0, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
typedef HRESULT(STDMETHODCALLTYPE* DICreateDevice_t)(void*, REFGUID, void**, void*);
typedef HRESULT(STDMETHODCALLTYPE* DISetCoop_t)(void*, HWND, DWORD);
static DICreateDevice_t o_CreateDevice = nullptr;
static DISetCoop_t o_SetCoop = nullptr;
static void* volatile g_diKeyboard = nullptr;
static void PatchSlot(void* obj, int slot, void* fn, void** orig) {
    void** vt = *(void***)obj;
    if (vt[slot] == fn) return;
    DWORD old;
    if (!VirtualProtect(&vt[slot], sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return;
    if (!*orig) *orig = vt[slot];
    vt[slot] = fn;
    VirtualProtect(&vt[slot], sizeof(void*), old, &old);
}
static HRESULT STDMETHODCALLTYPE h_SetCoop(void* dev, HWND w, DWORD flags) {
    DWORD f = flags;
    if (dev == g_diKeyboard && (flags & 0x1)) f = (flags & ~(0x1u | 0x10u)) | 0x2;   // EXCLUSIVE, NOWINKEY -> NONEXCLUSIVE
    Log("dinput: SetCooperativeLevel %s flags 0x%lx -> 0x%lx", dev == g_diKeyboard ? "keyboard" : "device", flags, f);
    return o_SetCoop(dev, w, f);
}
static HRESULT STDMETHODCALLTYPE h_CreateDevice(void* di, REFGUID g, void** dev, void* outer) {
    HRESULT hr = o_CreateDevice(di, g, dev, outer);
    if (SUCCEEDED(hr) && dev && *dev) {
        if (IsEqualGUID(g, kSysKeyboard)) g_diKeyboard = *dev;
        PatchSlot(*dev, 13, (void*)h_SetCoop, (void**)&o_SetCoop);
    }
    return hr;
}
static void HookDirectInput(void* di) { PatchSlot(di, 3, (void*)h_CreateDevice, (void**)&o_CreateDevice); }

typedef HRESULT(WINAPI* DI8Create_t)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
extern "C" HRESULT WINAPI DirectInput8Create(HINSTANCE inst, DWORD ver, REFIID riid, LPVOID* out, LPUNKNOWN outer) {
    static DI8Create_t real = nullptr;
    if (!real) {
        wchar_t path[MAX_PATH]; GetSystemDirectoryW(path, MAX_PATH);
        HMODULE h = LoadLibraryW((std::wstring(path) + L"\\dinput8.dll").c_str());
        if (h) real = (DI8Create_t)GetProcAddress(h, "DirectInput8Create");
    }
    HRESULT hr = real ? real(inst, ver, riid, out, outer) : E_FAIL;
    if (SUCCEEDED(hr) && out && *out) HookDirectInput(*out);
    return hr;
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

// A picture file as RGBA pixels (planting from pictures): decoded with WIC on the calling thread.
bool LoadImageRGBA(const std::wstring& path, std::vector<unsigned char>& px, unsigned& w, unsigned& h) {
    static IWICImagingFactory* wic = nullptr;
    if (!wic) { CoInitializeEx(nullptr, COINIT_MULTITHREADED); if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) { wic = nullptr; return false; } }
    IWICBitmapDecoder* dec = nullptr; IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* cv = nullptr; bool ok = false;
    if (SUCCEEDED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &dec)) &&
        SUCCEEDED(dec->GetFrame(0, &fr)) && SUCCEEDED(wic->CreateFormatConverter(&cv)) &&
        SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        UINT ww = 0, hh = 0; cv->GetSize(&ww, &hh); px.resize((size_t)ww * hh * 4);
        ok = ww && hh && SUCCEEDED(cv->CopyPixels(nullptr, ww * 4, (UINT)px.size(), px.data())); w = ww; h = hh;
    }
    if (cv) cv->Release(); if (fr) fr->Release(); if (dec) dec->Release();
    return ok;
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
static bool g_kbPoll = false;          // a mod text field is active: the keyboard comes from the game's key states
static LRESULT CALLBACK GetMsgProc(int code, WPARAM wp, LPARAM lp) {
    MSG* m = (MSG*)lp;
    if (code == HC_ACTION && wp == PM_REMOVE && m && ImGui::GetCurrentContext()) {
        UINT msg = m->message;
        ImGuiIO& io = ImGui::GetIO();
        bool keyMsg = msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_CHAR || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP;
        if (keyMsg && g_kbPoll) m->message = WM_NULL;          // typed through PollKeyboard; no double letters
        else if (m->hwnd == g_hwnd && (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP || msg == WM_SYSCHAR)) {
            m->message = WM_NULL;   // the game reads keys through DirectInput; Alt alone would open the window menu and stop the game
        }
        else if (m->hwnd == g_hwnd) {
            bool anyMouse = msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST;
            bool wheel = msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL;
            if (!anyMouse || wheel) ImGui_ImplWin32_WndProcHandler(m->hwnd, msg, m->wParam, m->lParam);
            bool mouseMsg = anyMouse && msg != WM_MOUSEMOVE;
            bool buttonMsg = mouseMsg && msg != WM_MOUSEWHEEL && msg != WM_MOUSEHWHEEL;
            if ((mouseMsg && io.WantCaptureMouse) || (buttonMsg && ui::WantsGameMouse()) || (keyMsg && io.WantTextInput))
                m->message = WM_NULL;      // the game does not see this message
        }
    }
    return CallNextHookEx(g_msgHook, code, wp, lp);
}

// Typing into the mod's fields (user, 2026-11-29: "text or digits cannot be typed"). The game takes the keyboard
// through DirectInput in exclusive mode (a DIEmWin window of DirectInput sits in the process): no WM_KEYDOWN / WM_CHAR
// reach the window, so neither the message hook nor GetAsyncKeyState see keys. The engine's C3D_INPUT object keeps
// the DirectInput key states (256 bytes, DIK codes - GetKeyDown is [this+k]); while a mod field is active they are
// read here, edit keys go to ImGui as keys, the others become characters through the keyboard layout. Alt+Shift or
// Ctrl+Shift switches the layout (Windows' own switch does not get the keys either).
static ImGuiKey DikToKey(int d) {
    switch (d) {
    case 0x0E: return ImGuiKey_Backspace; case 0xD3: return ImGuiKey_Delete; case 0xCB: return ImGuiKey_LeftArrow;
    case 0xCD: return ImGuiKey_RightArrow; case 0xC8: return ImGuiKey_UpArrow; case 0xD0: return ImGuiKey_DownArrow;
    case 0xC7: return ImGuiKey_Home; case 0xCF: return ImGuiKey_End; case 0xC9: return ImGuiKey_PageUp; case 0xD1: return ImGuiKey_PageDown;
    case 0x1C: return ImGuiKey_Enter; case 0x9C: return ImGuiKey_KeypadEnter; case 0x01: return ImGuiKey_Escape; case 0x0F: return ImGuiKey_Tab;
    case 0xD2: return ImGuiKey_Insert;
    case 0x1E: return ImGuiKey_A; case 0x2E: return ImGuiKey_C; case 0x2F: return ImGuiKey_V; case 0x2D: return ImGuiKey_X;
    case 0x2C: return ImGuiKey_Z; case 0x15: return ImGuiKey_Y;
    }
    return ImGuiKey_None;
}
// Win key / Alt+Tab (user, 2026-11-29: "cannot switch to another window"): each press is logged with what the
// window and the mod were doing, and whether the game kept the foreground a second later.
static void SysKeyDiag() {
    static bool winPrev = false, tabPrev = false; static DWORD checkAt = 0; static const char* what = "";
    const unsigned char* k = eng::KeyStates();
    bool win = (GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000 || (k && (k[0xDB] || k[0xDC]));
    bool tab = ((GetAsyncKeyState(VK_MENU) & 0x8000) && (GetAsyncKeyState(VK_TAB) & 0x8000)) || (k && k[0x38] && k[0x0F]);
    if ((win && !winPrev) || (tab && !tabPrev)) {
        what = win ? "Win" : "Alt+Tab";
        RECT clip{}; GetClipCursor(&clip);
        Log("syskey: %s pressed, game in front %d, mod text field %d, mouse over mod %d, cursor clip %ld,%ld-%ld,%ld",
            what, GetForegroundWindow() == g_hwnd, (int)g_kbPoll, (int)ImGui::GetIO().WantCaptureMouse, clip.left, clip.top, clip.right, clip.bottom);
        checkAt = GetTickCount() + 1000;
    }
    if (checkAt && GetTickCount() > checkAt) {
        checkAt = 0;
        wchar_t cls[64] = {}; GetClassNameW(GetForegroundWindow(), cls, 64);
        Log("syskey: 1 s after %s the game is %s (foreground class %ls)", what, GetForegroundWindow() == g_hwnd ? "STILL IN FRONT" : "left", cls);
    }
    winPrev = win; tabPrev = tab;
}
static void PollKeyboard(ImGuiIO& io, bool foreground) {
    static bool prev[256] = {}; static DWORD downAt[256] = {}, lastRep[256] = {};
    static HKL layout = nullptr; static bool caps = false;
    const unsigned char* k = eng::KeyStates();
    bool want = foreground && io.WantTextInput && k;
    if (!want) {
        if (g_kbPoll) {           // field left: release what was pressed
            for (int d = 0; d < 256; ++d) if (prev[d]) { ImGuiKey key = DikToKey(d); if (key != ImGuiKey_None) io.AddKeyEvent(key, false); prev[d] = false; }
            io.AddKeyEvent(ImGuiMod_Ctrl, false); io.AddKeyEvent(ImGuiMod_Shift, false); io.AddKeyEvent(ImGuiMod_Alt, false);
            g_kbPoll = false;
        }
        return;
    }
    if (!g_kbPoll) {              // typing starts: the window's current layout, keys already held do not type
        layout = GetKeyboardLayout(GetWindowThreadProcessId(g_hwnd, nullptr));
        caps = (GetKeyState(VK_CAPITAL) & 1) != 0;
        for (int d = 0; d < 256; ++d) prev[d] = k[d] != 0;
        g_kbPoll = true;
        Log("typing: keyboard from the game's key states, layout %p", layout);
    }
    bool shift = k[0x2A] || k[0x36], ctrl = k[0x1D] || k[0x9D], alt = k[0x38] || k[0xB8], altGr = k[0xB8] != 0;
    io.AddKeyEvent(ImGuiMod_Ctrl, ctrl && !altGr); io.AddKeyEvent(ImGuiMod_Shift, shift); io.AddKeyEvent(ImGuiMod_Alt, alt && !altGr);
    BYTE ks[256] = {};
    if (shift) ks[VK_SHIFT] = ks[k[0x2A] ? VK_LSHIFT : VK_RSHIFT] = 0x80;
    if (ctrl || altGr) ks[VK_CONTROL] = ks[VK_LCONTROL] = 0x80;
    if (alt) { ks[VK_MENU] = 0x80; ks[altGr ? VK_RMENU : VK_LMENU] = 0x80; }
    if (caps) ks[VK_CAPITAL] = 1;
    DWORD now = GetTickCount();
    auto type = [&](int d) {
        if ((ctrl && !altGr) || (alt && !altGr)) return;                // shortcuts, not letters
        UINT sc = (UINT)(d & 0x7F) | ((d & 0x80) ? 0xE000u : 0u);
        UINT vk = MapVirtualKeyExW(sc, MAPVK_VSC_TO_VK_EX, layout);
        if (!vk || DikToKey(d) != ImGuiKey_None && d != 0x1E && d != 0x2E && d != 0x2F && d != 0x2D && d != 0x2C && d != 0x15) return;
        if (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE) ks[VK_NUMLOCK] = 1;
        ks[vk] = 0x80; wchar_t buf[8];
        int n = ToUnicodeEx(vk, sc & 0xFF, ks, buf, 8, 4, layout);
        ks[vk] = 0;
        for (int i = 0; i < n; ++i) if (buf[i] >= 32 && buf[i] != 127) io.AddInputCharacterUTF16(buf[i]);
    };
    for (int d = 1; d < 256; ++d) {
        bool dn = k[d] != 0;
        if (d == 0x2A || d == 0x36 || d == 0x1D || d == 0x9D || d == 0x38 || d == 0xB8) { prev[d] = dn; continue; }   // modifiers
        ImGuiKey key = DikToKey(d);
        if (dn != prev[d]) {
            prev[d] = dn;
            if (key != ImGuiKey_None) io.AddKeyEvent(key, dn);
            if (dn) {
                downAt[d] = lastRep[d] = now;
                if (d == 0x3A) { caps = !caps; continue; }
                type(d);
            }
        } else if (dn && d != 0x3A && now - downAt[d] > 450 && now - lastRep[d] > 35) { lastRep[d] = now; type(d); }
    }
    // Alt+Shift / Ctrl+Shift: next keyboard layout (on the press of the second key)
    static bool combo = false;
    bool c = shift && (alt || ctrl);
    if (c && !combo) {
        HKL list[16]; int n = GetKeyboardLayoutList(16, list);
        for (int i = 0; i < n; ++i) if (list[i] == layout) { layout = list[(i + 1) % n]; break; }
        Log("typing: layout %p", layout);
    }
    combo = c;
}

// what a player's bug report needs: the Windows build and the graphics card the game runs on
static void LogSystem() {
    OSVERSIONINFOW os{ sizeof(os) };
    if (auto ver = (LONG(WINAPI*)(OSVERSIONINFOW*))GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")) ver(&os);
    DXGI_ADAPTER_DESC a{}; IDXGIDevice* dx = nullptr; IDXGIAdapter* ad = nullptr;
    if (SUCCEEDED(g_dev->QueryInterface(__uuidof(IDXGIDevice), (void**)&dx)) && dx) { if (SUCCEEDED(dx->GetAdapter(&ad)) && ad) { ad->GetDesc(&a); ad->Release(); } dx->Release(); }
    Log("system: Windows %lu.%lu.%lu, GPU %ls (vendor 0x%x, %u MB), feature level 0x%x", os.dwMajorVersion, os.dwMinorVersion, os.dwBuildNumber,
        a.Description, a.VendorId, (unsigned)(a.DedicatedVideoMemory >> 20), (unsigned)g_dev->GetFeatureLevel());
}

static bool InitOverlay(IDXGISwapChain* sc) {
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&g_dev))) return false;
    g_dev->GetImmediateContext(&g_ctx);
    DXGI_SWAP_CHAIN_DESC d{}; sc->GetDesc(&d);
    g_hwnd = d.OutputWindow; g_sc = sc;
    Log("overlay: swapchain %p, window %p, %ux%u", sc, g_hwnd, d.BufferDesc.Width, d.BufferDesc.Height);
    LogSystem();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    g_iniPath = WideToUtf8(GameDir() + L"DistrictPlanner.ini");
    io.IniFilename = g_iniPath.c_str();
    ui::ApplyStyle();
    wchar_t win[MAX_PATH]; GetWindowsDirectoryW(win, MAX_PATH);
    // Segoe UI (Latin, Cyrillic, Arabic) with fallbacks merged in: Microsoft YaHei for Chinese, Tahoma for Arabic
    // presentation forms. The atlas is dynamic (ImGui 1.92+), glyphs are rasterised when first used.
    auto fontPath = [&](const wchar_t* f) { std::wstring p = std::wstring(win) + L"\\Fonts\\" + f;
        return GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES ? std::string() : WideToUtf8(p); };
    std::string font = fontPath(L"segoeui.ttf");
    if (font.empty() || !io.Fonts->AddFontFromFileTTF(font.c_str(), 19.0f)) io.Fonts->AddFontDefault();
    for (const wchar_t* f : { L"tahoma.ttf", L"msyh.ttc", L"simsun.ttc" }) {
        std::string p = fontPath(f);
        if (p.empty()) continue;
        ImFontConfig cfg; cfg.MergeMode = true;
        io.Fonts->AddFontFromFileTTF(p.c_str(), 19.0f, &cfg);
        if (wcscmp(f, L"msyh.ttc") == 0) break;   // simsun only when YaHei is missing
    }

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
    float scale = 1;   // the whole interface is laid out smaller and drawn scaled: fits small screens, readable on 4K
    {   ImGuiIO& sio = ImGui::GetIO(); scale = ui::Scale(sio.DisplaySize.y);
        sio.DisplaySize = ImVec2(sio.DisplaySize.x / scale, sio.DisplaySize.y / scale); sio.DisplayFramebufferScale = ImVec2(scale, scale); }
    {   // Poll the mouse directly: the game does not always pump button messages through its queue.
        ImGuiIO& mio = ImGui::GetIO();
        bool active = GetForegroundWindow() == g_hwnd;
        POINT pt;
        eng::g_gameGuiHidden = eng::GameGuiHiddenNow();
        if (eng::g_gameGuiHidden) active = false;      // hidden with the game's interface: our windows take no mouse
        if (active && GetCursorPos(&pt) && ScreenToClient(g_hwnd, &pt)) mio.AddMousePosEvent(pt.x / scale, pt.y / scale);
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
    DIAG_GUARD("kb.poll", PollKeyboard(ImGui::GetIO(), GetForegroundWindow() == g_hwnd && !eng::g_gameGuiHidden));
    DIAG_GUARD("kb.sys", SysKeyDiag());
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
    // crash at start-up, so wait until the engine is running and then give it a few more seconds. No time limit:
    // a slow PC loads for minutes, and hooking before the game's own swap chain exists crashes it.
    while (!eng::CameraSeen()) Sleep(100);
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
        // SOVIET64.exe: DirectX 11.1, SOVIET.exe: DirectX 11.0; act as a plain proxy elsewhere
        if (_wcsicmp(name.c_str(), L"SOVIET64.exe") != 0 && _wcsicmp(name.c_str(), L"SOVIET.exe") != 0) return TRUE;
        Log("DistrictPlanner loaded into %ls", name.c_str());
        diag::Install();
        eng::InstallIatHooks();
        CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
    }
    return TRUE;
}

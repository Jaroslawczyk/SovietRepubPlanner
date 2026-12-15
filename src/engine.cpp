// Access to the game engine (C3DDLL64.dll) through IAT hooks in SOVIET64.exe.
#include <intrin.h>
#include <deque>
#include "common.h"
#include <psapi.h>
#include <cmath>
#include <algorithm>
#include <queue>
#include <cstring>
#include <mutex>
#include <string>
#include <map>
#include <set>
#include <atomic>

namespace eng {

bool g_hideMouse = false;
bool g_blockMouseButtons = false, g_blockMouseMove = false, g_blockKeys = false, g_modWantsEsc = false;
std::atomic<bool> g_escHit{ false };
// debug: a click the game would have seen while the mod blocks the mouse (finding how a building window opens)
static void LogEsc(const char* w, void* s) { static int n = 0; if (n < 30) { ++n; Log("esc seen by the game: %s obj %p", w, s); } }
static void LogBlockedClick(const char* what) { static DWORD last = 0; static int n = 0; if (n < 40 && GetTickCount() - last > 300) { ++n; last = GetTickCount(); Log("game click blocked: %s", what); } }
// The game reads the wheel only as its ZOOM axis (-120 a notch) - no wheel message reaches our window, so the vehicle
// cards could not be scrolled (user, 2026-11-28). Over the panel the axis value is handed to ImGui instead.
int g_frame = 0; static std::atomic<float> g_wheelPending{ 0 }; static int g_wheelFrame = -1;
float TakeWheel() { return g_wheelPending.exchange(0); }

static void* g_camera = nullptr;
static void* g_terrain = nullptr;
static M4 g_viewProj{}, g_invViewProj{};
static bool g_matOk = false;

// ---- originals ----
typedef void  (*CamSetV3_t)(void*, V3*);
typedef float (*TerrHeight_t)(void*, V3*);
typedef bool  (*TerrRay_t)(void*, V3*, V3*, V3*, bool, bool, float);
typedef bool  (*InBool_t)(void*);
typedef bool  (*InKey_t)(void*, int);
typedef V3*   (*InV3_t)(void*, V3*);
typedef void* (*CamMat_t)(void*, void*);

static CamSetV3_t   o_ViewSetPosition;
static TerrHeight_t o_TerrHeight;
static TerrRay_t    o_TerrRay;
static InBool_t     o_LPress, o_LDown, o_LPressA, o_RPress, o_RDown, o_RPressA, o_MDown;
static InKey_t      o_KeyDown, o_KeyPress;
static InV3_t       o_MouseRel;
typedef float (*InAxis_t)(void*, char*, int*, float, float);
static InV3_t       o_MouseSolid, o_MouseSolidInv;
static InAxis_t     o_AxisValue;
static CamMat_t     f_ViewGetMatrix, f_ProjGetMatrix;

static float g_lookDx = 0, g_lookDy = 0, g_lookDz = 0; static bool g_lookOn = false;     // debug: shift the view (screenshots of a spot)
typedef void (*CamVec_t)(void*, V3*);
static CamVec_t o_ViewSetLookAt = nullptr;
static V3 g_lastLook{}, g_lastPos{};
static void h_ViewSetLookAt(void* self, V3* p) {
    if (p) g_lastLook = *p;
    if (g_lookOn && p) { p->x += g_lookDx; p->y += g_lookDy; p->z += g_lookDz; }
    o_ViewSetLookAt(self, p);
}
static void h_ViewSetPosition(void* self, V3* p) {
    if (g_camera != self) { Log("camera = %p", self); g_camera = self; }
    if (p) g_lastPos = *p;
    if (g_lookOn && p) { p->x += g_lookDx; p->y += g_lookDy; p->z += g_lookDz; }
    o_ViewSetPosition(self, p);
}
// (while a bridge preview runs: the points the game found under the ground - its "a hill is in the way")
static bool g_capTerr; static char g_capBuf[600]; static int g_capLen, g_capN;
static float h_TerrHeight(void* self, V3* p) {
    if (g_terrain != self) { Log("terrain = %p (height)", self); g_terrain = self; }
    // test (DistrictPlanner.portaldbg, DX11.1 only): the game's tunnel portal check asks the ground at each tunnel end -
    // it draws the portal only when ground - 1.5 m <= end height
    static const bool dbgPortal = GetFileAttributesW((GameDir() + L"DistrictPlanner.portaldbg").c_str()) != INVALID_FILE_ATTRIBUTES;
    if (dbgPortal && (BYTE*)_ReturnAddress() == (BYTE*)GetModuleHandleW(nullptr) + 0x58ac4e) {
        static std::map<std::pair<int, int>, float> seen; const V3 q = *p; const float g = o_TerrHeight(self, p);
        auto it = seen.try_emplace({ (int)q.x, (int)q.z }, -1e9f).first; static int lines = 0;
        if (fabsf(it->second - g) > 0.5f && lines++ < 200) { it->second = g; Log("portal end %.1f %.1f y %.1f ground %.1f", q.x, q.z, q.y, g); }
        return g;
    }
    if (!g_capTerr) return o_TerrHeight(self, p);
    const V3 q = *p; const float g = o_TerrHeight(self, p);
    const size_t ra = (BYTE*)_ReturnAddress() - (BYTE*)GetModuleHandleW(nullptr);
    if (ra > 0x52d600 && ra < 0x52d8a0 && g_capN++ < 8 && g_capLen < (int)sizeof(g_capBuf) - 60)   // (the hill check itself, DX11.1)
        g_capLen += snprintf(g_capBuf + g_capLen, sizeof(g_capBuf) - g_capLen, " (%.1f %.1f y %.1f g %.1f)", q.x, q.z, q.y, g);
    return g;
}
static bool h_TerrRay(void* self, V3* a, V3* b, V3* out, bool f1, bool f2, float f) {
    if (g_terrain != self) { Log("terrain = %p (ray)", self); g_terrain = self; }
    return o_TerrRay(self, a, b, out, f1, f2, f);
}
// ---- auto-build through the game's own construction tool ----
// While the player has a building selected in the game's build menu, the game reports its cursor every frame
// (EditorSetCursorSingle: type, position, rotation). The mod then feeds the game a fake mouse position, a fake
// rotation-wheel value and a fake click, so the game itself places the building (and charges for it) exactly as
// if the player had clicked there.
struct AutoJob { V3 pos; float rot; };
static std::mutex g_abMx;
static std::vector<AutoJob> g_abJobs;
static std::atomic<bool> g_abActive{ false };
static std::atomic<int> g_abDone{ 0 }, g_abFailed{ 0 }, g_abLeft{ 0 };
static size_t g_abIdx = 0;
static int g_abPhase = 0, g_abTicks = 0, g_abStable = 0, g_abRotTries = 0;
static V3 g_abAim{};
static float g_abSpoofX = 0, g_abSpoofY = 0, g_abAxis = 0, g_abRadPerNotch = 0, g_abRotBefore = 0;
static bool g_abClick = false, g_abAxisSent = false;
static float g_abLastNotches = 0;
static void* g_bld = nullptr; static void* g_path = nullptr;
int Occupied(float x, float z);
bool WorldToScreen(const V3& w, float sw, float sh, float& sx, float& sy);
float TerrainHeight(float x, float z);
static std::atomic<DWORD> g_curTick{ 0 };
static int g_curType = -1; static V3 g_curPos{}; static float g_curRot = 0;
static float g_abW = 1920, g_abH = 1080;
static int g_abRetry = 0;
static std::atomic<DWORD> g_rotTick{ 0 }, g_typeTick{ 0 };
static std::atomic<float> g_lastRot{ 0 };
static char g_lastTypeName[96] = "";
float CursorRot();
bool CursorActive();
static std::atomic<int> g_dbgSet{ 0 }, g_dbgClear{ 0 }, g_dbgPoll{ 0 };

static std::atomic<int> g_dbgCalls[6];
static bool t_press = false, t_drag = false, t_dragPress = false; static float t_rel[3] = {}, t_solid[2] = {}; static int t_lines = 0, t_after = 0;
static std::atomic<int> g_abPressGen{ 0 };
// The game polls the mouse from two threads; a scripted "press" event must reach each of them exactly once
// (for a few milliseconds, so every caller within that thread's frame sees it).
static bool ScriptPress() {
    thread_local int seen = -1; thread_local ULONGLONG since = 0;
    int gen = g_abPressGen;
    LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t);
    ULONGLONG ms = (ULONGLONG)(t.QuadPart * 1000 / f.QuadPart);
    if (seen != gen) { seen = gen; since = ms; }
    return ms - since < 6;
}
static void ScriptTick();
static int g_abPressAge = 0;      // frames the scripted button has been down; the game's line tools want a single press event
static bool g_abRClick = false; static int g_abMode = 0;   // 0 = buildings, 1 = scripted clicks (roads, paths)
static bool Spoof();
#define MB_HOOK(name, orig) static bool name(void* s) { if (Spoof()) return false; return g_blockMouseButtons ? false : orig(s); }
static bool h_LPress(void* s) { if (Spoof()) ++g_dbgCalls[0]; if (Spoof()) return g_abClick && (true); if (g_blockMouseButtons) { if (o_LPress(s)) LogBlockedClick("LPress"); return false; } return o_LPress(s); }
static bool h_LDown(void* s) { static DWORD t = 0; if (t != GetCurrentThreadId()) { t = GetCurrentThreadId(); Log("input polled on thread %lu", t); } if (Spoof()) ++g_dbgCalls[1]; if (Spoof()) return g_abClick; return g_blockMouseButtons ? false : o_LDown(s); }   // polled every frame
static bool h_LPressA(void* s) { if (Spoof()) ++g_dbgCalls[2]; if (Spoof()) return g_abClick && (true); if (g_blockMouseButtons) { if (o_LPressA(s)) LogBlockedClick("LPressAOff"); return false; } return o_LPressA(s); }
static bool h_RPress(void* s)  { if (Spoof()) return g_abRClick; return g_blockMouseButtons ? false : o_RPress(s); }
static bool h_RDown(void* s)   { if (Spoof()) return g_abRClick; return g_blockMouseButtons ? false : o_RDown(s); }
static bool h_RPressA(void* s) { if (Spoof()) return g_abRClick; return g_blockMouseButtons ? false : o_RPressA(s); }
MB_HOOK(h_MDown, o_MDown)
// Named buttons ("actions") of the game's input layer; logged to learn which ones the line tools poll.
typedef bool (*InName_t)(void*, char*);
static InName_t o_BtnDown, o_BtnPress;
char g_scriptButton[64] = "MOUSEDRAG";   // the named button the line tools read while the left button is held
static bool ReadMem(const void* p, void* out, size_t n); static bool ReadPiece(BYTE* e, std::vector<V3>& pts); static void NetReport(V3 c, float r); static void GameThreadTick(); static void CamMoveNow(); static std::atomic<bool> g_camMove{ false }; static V3 g_camDelta{}; static void DumpLoadNow(); static void DumpRoadsNow(); extern std::atomic<bool> g_dumpRoads; static std::atomic<bool> g_dumpLoad{ false };
// Test: DistrictPlanner.press holds a named button ("GAMEPAD_CONFIRM"): it reads as pressed once - menus work even
// while the desktop is locked and no real input reaches the game.
static char g_fakeBtn[64] = ""; static int g_fakeLeft = 0;
static bool FakeButton(const char* kind, const char* name) {
    static DWORD last = 0;
    if (GetTickCount() - last > 500) {
        last = GetTickCount();
        std::wstring f = GameDir() + L"DistrictPlanner.press";
        if (FILE* fp = _wfopen(f.c_str(), L"r")) {
            char b[64] = ""; if (fgets(b, sizeof(b), fp)) { b[strcspn(b, "\r\n ")] = 0; strcpy_s(g_fakeBtn, b); g_fakeLeft = 1; }
            fclose(fp); DeleteFileW(f.c_str()); Log("fake button '%s'", g_fakeBtn);
        }
    }
    if (g_fakeLeft > 0 && name && strcmp(name, g_fakeBtn) == 0) { if (kind[0] == 'p') --g_fakeLeft; return true; }
    return false;
}
bool g_gameGuiHidden = false;
// the engine's C3D_INPUT object: its first 256 bytes are the DirectInput key states (DIK codes, GetKeyDown = [this+k])
void* volatile g_inputObj = nullptr;
const unsigned char* KeyStates() { return (const unsigned char*)g_inputObj; }
static bool NamedButton(InName_t orig, const char* kind, void* s, char* name) {
    g_inputObj = s;
    bool v = orig(s, name) || FakeButton(kind, name);
    if (name && kind[0] == 'p' && strcmp(name, "TOOL_CANCEL") == 0) DIAG_GUARD("game.tick", GameThreadTick());
    // typing into a mod text field (user, 2026-11-29: the camera moved and hot keys fired while typing a text): every
    // keyboard-driven named button reads as released; the mouse ones stay
    if (g_blockKeys && name && strncmp(name, "MOUSE", 5) != 0 && !(kind[0] == 'p' && g_fakeLeft >= 0 && g_fakeBtn[0] && strcmp(name, g_fakeBtn) == 0)) v = false;
    if (v && name && strcmp(name, "MOUSEDRAG") == 0) { if (kind[0] == 'd') t_drag = true; else t_dragPress = true; }
    if (v && g_modWantsEsc && name && strstr(name, "ESC")) v = false;
    if (v && g_blockMouseButtons && name && strncmp(name, "MOUSE", 5) == 0 && strcmp(name, "MOUSEDRAG") != 0) { LogBlockedClick(name); v = false; }

    static std::vector<std::string> seen; static std::mutex mx; static int trues = 0;
    std::lock_guard<std::mutex> l(mx);
    std::string key = std::string(kind) + (name ? name : "?");
    bool known = false; for (auto& k : seen) if (k == key) known = true;
    if (!known && seen.size() < 200) { seen.push_back(key); Log("BUTTON %s '%s' polled (script %d)", kind, name ? name : "?", (int)g_abActive); }
    if (v && trues < 60 && !(name && strcmp(name, "MOUSEDRAG") == 0 && trues > 8)) { ++trues; Log("BUTTON %s '%s' = true", kind, name ? name : "?"); }
    return v;
}
// CommonInterfaceGetButtonPressed(a, b, c, d) -> int: the one mouse path the mod did not hook (user, 2026-11-30: a
// building window opened under a zone pick). Logged; while the mod blocks the mouse it returns the idle value.
typedef int (*InPressed_t)(void*, bool, bool, bool, bool);
static InPressed_t o_BtnPressed;
static int h_BtnPressed(void* s, bool a, bool b, bool c, bool d) {
    int v = o_BtnPressed(s, a, b, c, d);
    static int idle = -12345; static int seen[8] = {}; static int nlog = 0;
    if (idle == -12345) idle = v;
    if (v != idle && nlog < 40) { ++nlog; Log("ButtonPressed(%d %d %d %d) = %d (idle %d)%s", a, b, c, d, v, idle, g_blockMouseButtons ? " BLOCKED" : ""); }
    (void)seen;
    if (g_blockMouseButtons && v != idle) return idle;
    return v;
}
// The game reads the mouse buttons straight from the C3D_INPUT object (+0x300 left down, +0x301 left press, +0x302 /
// +0x303 right; C3DDLL64 GetMouseLeft*/Right* only return these bytes), so hooking the getters did not stop a click on
// a building from opening its window under a mod pick (user, 2026-11-30). After the game refreshes its input the bytes
// are cleared while the mod holds the mouse.
typedef void (*InRefresh_t)(void*, void*, void*);
static InRefresh_t o_InRefresh;
static void h_InRefresh(void* s, void* hwnd, void* timer) {
    o_InRefresh(s, hwnd, timer);
    if (g_blockMouseButtons && s) {
        BYTE* b = (BYTE*)s;
        if (b[0x301] || b[0x303]) LogBlockedClick(b[0x301] ? "left (input +0x301)" : "right (input +0x303)");
        b[0x300] = b[0x301] = b[0x302] = b[0x303] = 0;
    }
    // Esc: key down [obj+1], key press [obj+0x101] (GetKeyDown / GetKeyPress read these bytes, the game too)
    // an Esc the mod took is swallowed until the key is released (held over several frames, the game still saw it)
    // (the press byte comes back for a few frames, also after the release: swallowed for 0.6 s)
    static DWORD swallowUntil = 0;
    if (s) { BYTE* b = (BYTE*)s;
        bool swallow = GetTickCount() < swallowUntil;
        if (b[0x101] && !swallow) { g_escHit = true; LogEsc("refresh +0x101", s); }
        if (g_modWantsEsc && b[0x101]) swallowUntil = GetTickCount() + 600;
        if (g_modWantsEsc || swallow || b[0x101] && GetTickCount() < swallowUntil) b[1] = b[0x101] = 0; }
}
static bool h_BtnDown(void* s, char* name) { return NamedButton(o_BtnDown, "down", s, name); }
static bool h_BtnPress(void* s, char* name) { return NamedButton(o_BtnPress, "press", s, name); }
// Esc (DIK 1) belongs to the mod while one of its windows is in front or a pick is on (user, 2026-11-30: "close a card
// with Esc"): the game does not see it, so its own menu does not open
static bool h_KeyDown(void* s, int k)  { g_inputObj = s; if (k == 1 && o_KeyDown(s, k)) LogEsc(g_modWantsEsc ? "KeyDown (blocked)" : "KeyDown", s); if (k == 1 && g_modWantsEsc) return false; return g_blockKeys ? false : o_KeyDown(s, k); }
static bool h_KeyPress(void* s, int k) { if (k == 1 && o_KeyPress(s, k)) LogEsc(g_modWantsEsc ? "KeyPress (blocked)" : "KeyPress", s); if (k == 1 && g_modWantsEsc) return false; return g_blockKeys ? false : o_KeyPress(s, k); }
static V3* h_MouseRel(void* s, V3* out) {
    V3* r = o_MouseRel(s, out);
    if (r && !g_abActive) { t_rel[0] = r->x; t_rel[1] = r->y; t_rel[2] = r->z; }
    // Zeroing this while the cursor is over the panel made the camera drift; only the auto-builder needs it.
    if (Spoof() && r) { r->x = r->y = r->z = 0; }
    // the wheel over our panel (user, 2026-11-28: scrolling the vehicle cards zoomed the map): only the movement is
    // left to the game (zeroing it made the camera drift), the wheel is ours
    if (r && g_blockMouseMove) r->z = 0;
    return r;
}

// While the cursor is over our panel the game is told the mouse is far off-screen, so its own
// buttons and tooltips underneath do not react.
static V3* h_MouseSolid(void* s, V3* out) {
    V3* r = o_MouseSolid(s, out);
    { static DWORD last = 0; static int n = 0; DWORD now = GetTickCount();
      if (r && n < 40 && now - last > 1500) { ++n; last = now; POINT pt; GetCursorPos(&pt); Log("MOUSESOLID %.2f %.2f %.2f | screen cursor %ld %ld", r->x, r->y, r->z, pt.x, pt.y); } }
    if (Spoof()) ++g_dbgCalls[3];
    if (r && !g_abActive) { t_solid[0] = r->x; t_solid[1] = r->y; }
    if (Spoof() && r) { r->x = g_abSpoofX; r->y = g_abSpoofY; }
    return r;
}
static V3* h_MouseSolidInv(void* s, V3* out) {
    V3* r = o_MouseSolidInv(s, out);
    if (Spoof() && r) { r->x = g_abSpoofX; r->y = g_abSpoofY; }
    return r;
}
static float h_AxisValue(void* s, char* name, int* a, float b, float c) {
    { static std::vector<std::string> seen; static std::mutex mx; std::lock_guard<std::mutex> l(mx);
      bool known = false; for (auto& k : seen) if (name && k == name) known = true;
      if (name && !known && seen.size() < 80) { seen.push_back(name); float v = o_AxisValue(s, name, a, b, c); Log("AXIS '%s' a=%d b=%.3f c=%.3f -> %.3f", name, a ? *a : -999, b, c, v); } }
    { float v = o_AxisValue(s, name, a, b, c); static int n = 0; if (v != 0 && n < 40 && name) { ++n; Log("AXISVAL '%s' = %.4f", name, v); } }
    if (g_abActive) {
        if (name && strcmp(name, "BUILDING_ROTATE") == 0) { float v = g_abAxis; if (v != 0) g_abAxisSent = true; return v; }
        return 0.0f;                         // no zoom / camera motion while the mod is placing buildings
    }
    if (g_blockMouseMove && name && strcmp(name, "ZOOM") == 0 && g_wheelFrame != g_frame) {
        g_wheelFrame = g_frame;
        float v = o_AxisValue(s, name, a, b, c);
        if (v != 0) { float cur = g_wheelPending.load(); g_wheelPending.store(cur + v / 120.0f); }
    }
    if (g_blockKeys) return 0.0f;                                        // typing: no camera keys
    return g_blockMouseMove ? 0.0f : o_AxisValue(s, name, a, b, c);   // camera zoom / rotation axes
}

// Diagnostics: record how the game calls its own terrain-edit and building-cursor functions.
typedef void (*TerrEdit_t)(void*, V3*, V3*, float, float, float, bool);
typedef void (*BldCursor_t)(void*, int, V3*, float, bool, float, bool);
typedef void (*BldVoid_t)(void*);
static TerrEdit_t o_EditToHeight; static BldCursor_t o_SetCursorSingle; static BldVoid_t o_AddCursor;
static void h_EditToHeight(void* s, V3* a, V3* b, float f1, float f2, float f3, bool flag) {
    static int n = 0;
    if (n < 40) { ++n; Log("EditToHeight this=%p a=(%.1f %.1f %.1f) b=(%.1f %.1f %.1f) f=%.3f %.3f %.3f flag=%d", s, a->x, a->y, a->z, b->x, b->y, b->z, f1, f2, f3, (int)flag); }
    o_EditToHeight(s, a, b, f1, f2, f3, flag);
}
static float WrapPi(float a) { while (a > 3.14159265f) a -= 6.2831853f; while (a < -3.14159265f) a += 6.2831853f; return a; }
static void AutoNext(bool ok) {
    if (ok) ++g_abDone; else ++g_abFailed;
    ++g_abIdx; g_abPhase = 10; g_abTicks = 0; g_abStable = 0; g_abRotTries = 0; g_abRetry = 0; g_abAxis = 0; g_abClick = false;
    g_abLeft = (int)(g_abJobs.size() - g_abIdx);
    if (g_abIdx >= g_abJobs.size()) { g_abActive = false; Log("autobuild: finished, placed %d, failed %d", (int)g_abDone, (int)g_abFailed); }
    else g_abAim = g_abJobs[g_abIdx].pos;
}
// One step per rendered frame. The game does not report where its building cursor is, so the mod simply puts
// the fake mouse on the screen point of the target, clicks, and then checks whether a building appeared there.
// If nothing appeared, the left button is held for a while (the game then levels the site itself) and the
// click is repeated once.
static void AutoTick() {
    std::lock_guard<std::mutex> l(g_abMx);
    if (!g_abActive || g_abIdx >= g_abJobs.size()) return;
    const AutoJob& job = g_abJobs[g_abIdx];
    ++g_abTicks;
    float sx, sy;
    if (!WorldToScreen({ job.pos.x, TerrainHeight(job.pos.x, job.pos.z), job.pos.z }, g_abW, g_abH, sx, sy) ||
        sx < 60 || sy < 70 || sx > g_abW - 60 || sy > g_abH - 190) {
        Log("autobuild: target %d is off screen or under the game HUD, skipped", (int)g_abIdx); AutoNext(false); return;
    }
    g_abSpoofX = sx; g_abSpoofY = sy;
    switch (g_abPhase) {
    case 10: {                               // turn the building: the game reports its angle every frame, the mod
        if (!CursorActive()) {               // feeds the rotation axis (1000 units = 1 rad) until it matches the plan
            if (g_abTicks > 240) { Log("autobuild: no building is selected in the game's build menu, stopped"); g_abActive = false; g_abAxis = 0; }
            break;
        }
        if (g_abAxis != 0) { if (g_abAxisSent || g_abTicks > 30) { g_abAxis = 0; g_abTicks = 0; } break; }
        if (g_abTicks < 4) break;            // let the game apply the previous pulse
        float diff = WrapPi(job.rot - CursorRot());
        if (fabsf(diff) < 0.012f || ++g_abRotTries > 30) {
            if (g_abRotTries > 30) Log("autobuild: target %d - rotation still off by %.3f rad", (int)g_abIdx, diff);
            g_abPhase = 0; g_abTicks = 0; break;
        }
        g_abAxis = diff * 1000.0f; g_abAxisSent = false; g_abTicks = 0;
        break; }
    case 0:                                  // aim: let the game move its cursor to the spot
        g_abClick = false;
        if (g_abTicks >= 25) { g_abPhase = 1; g_abTicks = 0; g_abClick = true; }
        break;
    case 1:                                  // click
        if (g_abTicks >= 3) { g_abClick = false; g_abPhase = 2; g_abTicks = 0; }
        break;
    case 2:                                  // did a building appear?
        if (g_abTicks >= 25) {
            bool ok = (Occupied(job.pos.x, job.pos.z) & 1) != 0;
            Log("autobuild: target %d at (%.0f %.0f), screen (%.0f %.0f), rot %.3f (wanted %.3f), try %d -> %s", (int)g_abIdx, job.pos.x, job.pos.z, sx, sy, CursorRot(), job.rot, g_abRetry, ok ? "placed" : "not placed");
            if (ok) AutoNext(true);
            else if (g_abRetry++ == 0) { g_abPhase = 3; g_abTicks = 0; g_abClick = true; }
            else AutoNext(false);
        }
        break;
    case 3:                                  // hold the button: the game levels the ground under the cursor
        if (g_abTicks >= 240) { g_abClick = false; g_abPhase = 0; g_abTicks = 0; }
        break;
    }
}
static void h_SetCursorSingle(void* s, int type, V3* pos, float rot, bool b1, float f2, bool b2) {
    g_curType = type; g_curPos = *pos; g_curRot = rot; g_curTick = GetTickCount(); ++g_dbgSet;
    if (g_bld != s) g_bld = s;
    o_SetCursorSingle(s, type, pos, rot, b1, f2, b2);
}
static BldVoid_t o_ClearCursor;
static void h_ClearCursor(void* s) { ++g_dbgClear; o_ClearCursor(s); }
static void h_AddCursor(void* s) {
    static int n = 0;
    if (n < 40) { ++n; Log("AddCursorBuildings this=%p", s); }
    o_AddCursor(s);
}

// More terrain-edit diagnostics: the game's flatten tool may use one of these instead of EditToHeight.
#define LOGV(name, fmt, ...) { static int n = 0; if (n < 60) { ++n; Log(name " this=%p p=(%.1f %.1f %.1f) " fmt, s, p->x, p->y, p->z, __VA_ARGS__); } }
typedef void (*EdLevel_t)(void*, V3*, float, float, float, bool);
typedef void (*EdRL_t)(void*, V3*, float, float, float, float, bool);
typedef void (*EdRLA_t)(void*, V3*, float, float, float, float, bool, float);
typedef float (*EdRLC_t)(void*, V3*, float, float, float, float, bool);
typedef void (*EdSWL_t)(void*, V3*, float, float, float, float, float, float, float, float, float);
static EdLevel_t o_EdLevel, o_EdSmooth; static EdRL_t o_EdRL; static EdRLA_t o_EdRLA; static EdRLC_t o_EdRLC; static EdSWL_t o_EdSWL;
static BldVoid_t o_RegenColl, o_RegenNorm;
static void h_EdLevel(void* s, V3* p, float a, float b, float c, bool d) { LOGV("EditLevel", "f=%.3f %.3f %.3f flag=%d", a, b, c, (int)d); o_EdLevel(s, p, a, b, c, d); }
static void h_EdSmooth(void* s, V3* p, float a, float b, float c, bool d) { LOGV("EditSmooth", "f=%.3f %.3f %.3f flag=%d", a, b, c, (int)d); o_EdSmooth(s, p, a, b, c, d); }
static void h_EdRL(void* s, V3* p, float a, float b, float c, float e, bool d) { LOGV("EditRaiseLower", "f=%.3f %.3f %.3f %.3f flag=%d", a, b, c, e, (int)d); o_EdRL(s, p, a, b, c, e, d); }
static void h_EdRLA(void* s, V3* p, float a, float b, float c, float e, bool d, float g) {
    static int n = 0;
    if (n >= 120) { o_EdRLA(s, p, a, b, c, e, d, g); return; }
    ++n;
    V3 q{ p->x, 0, p->z }; float h0 = o_TerrHeight(s, &q);
    V3 keep = *p;
    o_EdRLA(s, p, a, b, c, e, d, g);
    V3 q2{ keep.x, 0, keep.z }; float h1 = o_TerrHeight(s, &q2);
    Log("GAME EdRLA tid=%lu p=(%.2f %.3f %.2f) a=%.6f b=%.6f c=%.7f e=%.6f flag=%d g=%.4f | h %.3f -> %.3f", GetCurrentThreadId(), keep.x, keep.y, keep.z, a, b, c, e, (int)d, g, h0, h1);
}
static float h_EdRLC(void* s, V3* p, float a, float b, float c, float e, bool d) { float r = o_EdRLC(s, p, a, b, c, e, d); LOGV("EditRaiseLowerAngleLimitGetCost", "f=%.3f %.3f %.3f %.3f flag=%d -> %.3f", a, b, c, e, (int)d, r); return r; }
static void h_EdSWL(void* s, V3* p, float a, float b, float c, float d, float e, float f, float g, float h, float i) { LOGV("EditSmoothWithLimits", "f=%.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f", a, b, c, d, e, f, g, h, i); o_EdSWL(s, p, a, b, c, d, e, f, g, h, i); }
static void h_RegenColl(void* s) { static int n = 0; if (n < 30) { ++n; Log("RegenerateCollisionDataSoviet this=%p", s); } o_RegenColl(s); }
static void h_RegenNorm(void* s) { static int n = 0; if (n < 30) { ++n; Log("RegenerateCollisionNormalDataSoviet this=%p", s); } o_RegenNorm(s); }

// ---- terrain levelling ----
// From the disassembly of C3D_TERRAIN::EditRaiseLower(pos, inner, outer, amount, limit, selfOpen):
//  - inner / outer are brush radii in heightmap texels; weight is 1 inside "inner" and falls to 0 at "outer";
//  - heights are normalised (0..1 of the terrain height scale); new = h + weight * amount;
//  - "limit" is a normalised target: raising stops at it, lowering stops at it, texels already past it are skipped;
//  - the heightmap texture must be open (HeightmapTextureOpen) or the engine reads a null buffer and crashes;
//    selfOpen = true makes the call open / close it itself;
//  - collision heights are refreshed by the call.
// A large amount with limit = target therefore puts every texel under the brush exactly on the target height.
// Runs from the Present hook: the texture is mapped on the D3D context, which is only safe on the render thread.
static std::mutex g_lvlMx;
static std::vector<V3> g_lvlPts;            // x, target height, z
static bool g_lvlExact = false;             // the points are heightmap texels themselves: each sets its one texel
static std::atomic<int> g_lvlLeft{ 0 };
static std::atomic<bool> g_grassStale{ false };    // the ground was changed: the grass is to be generated again
static std::atomic<DWORD> g_treeCut{ 0 };     // a tree delete asked for and not yet done (the ground waits, 2 s at most)
static int g_lvlStage = 0;                  // 0 edit, 1 verify
static BldVoid_t f_HmOpen, f_HmClose;
typedef float (*TerrScale_t)(void*);
static TerrScale_t f_TerrScale;

static double GameMemGB() {
    PROCESS_MEMORY_COUNTERS_EX pm{}; pm.cb = sizeof(pm);
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pm, sizeof(pm));
    return pm.PrivateUsage / 1073741824.0;
}
bool TerrainGrid(float& originX, float& originZ, float& step) {
    if (!g_terrain) return false;
    const BYTE* tb = (const BYTE*)g_terrain; const float* tf = (const float*)(tb + 0x878);
    const unsigned texW = *(const unsigned*)(tb + 0x220);
    if (texW < 16 || texW > 65536 || !(tf[1] > 10)) return false;
    originX = tf[6]; originZ = tf[8]; step = tf[1] / texW; return true;
}
void QueueLevel(const std::vector<V3>& pts, bool exact) {
    std::lock_guard<std::mutex> l(g_lvlMx);
    g_lvlPts = pts; g_lvlStage = 0; g_lvlExact = exact;
    g_lvlLeft = (int)pts.size();
    Log("level: queued %d points, game %.2f GB", (int)pts.size(), GameMemGB());
}
int LevelPending() { return g_lvlLeft; }

void LevelTick() {
    if (!g_lvlLeft || !g_terrain || !o_EdRL || !o_TerrHeight) return;
    if (g_treeCut && GetTickCount() - g_treeCut < 2000) return;
    std::lock_guard<std::mutex> l(g_lvlMx);
    if (!f_HmOpen) {
        HMODULE c3d = EngineModule();
        f_HmOpen = (BldVoid_t)GetProcAddress(c3d, "?HeightmapTextureOpen@C3D_TERRAIN@@QEAAXXZ");
        f_HmClose = (BldVoid_t)GetProcAddress(c3d, "?HeightmapTextureClose@C3D_TERRAIN@@QEAAXXZ");
        f_TerrScale = (TerrScale_t)GetProcAddress(c3d, "?GetTerrainHeight@C3D_TERRAIN@@QEAAMXZ");
    }
    float scale = f_TerrScale ? f_TerrScale(g_terrain) : 0;
    if (!f_HmOpen || !f_HmClose || !(scale > 1.0f && scale < 100000.0f)) {
        Log("level: unavailable (open %p, close %p, height scale %.3f)", f_HmOpen, f_HmClose, scale);
        g_lvlLeft = 0; return;
    }
    if (g_lvlStage == 1) {                   // next frame: report how flat it became
        float worst = 0; int off = 0;
        for (auto& t : g_lvlPts) {
            V3 p{ t.x, 0, t.z };
            float d = fabsf(o_TerrHeight(g_terrain, &p) - t.y);
            if (d > worst) worst = d;
            if (d > 0.3f) ++off;
        }
        { V3 p0{ g_lvlPts[0].x, 0, g_lvlPts[0].z }; Log("level: first point target %.2f, now %.2f", g_lvlPts[0].y, o_TerrHeight(g_terrain, &p0)); }
        Log("level: done, worst deviation %.2f m, points off by more than 0.3 m: %d of %d, game %.2f GB", worst, off, (int)g_lvlPts.size(), GameMemGB());
        g_lvlLeft = 0; return;
    }
    float worst = 0;
    // world height = origin.y + normalised * scale; the terrain origin vector sits at +0x890 (x, y, z), as used by
    // the engine's own world -> texel conversion
    const float* tf = (const float*)((const BYTE*)g_terrain + 0x878);
    float originY = tf[7];
    Log("level: heightmap %u x %u texels; terrain floats", *(const unsigned*)((const BYTE*)g_terrain + 0x220), *(const unsigned*)((const BYTE*)g_terrain + 0x224));
    Log("level: terrain floats %.2f %.2f %.2f %.2f %.2f %.2f | origin %.2f %.2f %.2f", tf[0], tf[1], tf[2], tf[3], tf[4], tf[5], tf[6], tf[7], tf[8]);
    if (!(fabsf(originY) < 5000.0f)) originY = 0;
    // The heightmap is coarse (about 10 m per texel on a 20 km map) and heights are interpolated between texels,
    // so every texel around a footprint point matters. Texels shared by neighbouring pads get the mean target.
    const BYTE* tb = (const BYTE*)g_terrain;
    unsigned texW = *(const unsigned*)(tb + 0x220), texH = *(const unsigned*)(tb + 0x224);
    float originX = tf[6], originZ = tf[8], sizeX = tf[1], sizeZ = tf[2];
    if (texW < 16 || texW > 65536 || texH < 16 || texH > 65536 || !(sizeX > 10) || !(sizeZ > 10)) {
        Log("level: unexpected terrain layout, cancelled"); g_lvlLeft = 0; return;
    }
    std::map<unsigned long long, std::pair<double, int>> cells;
    for (auto& t : g_lvlPts) {
        V3 p{ t.x, 0, t.z };
        float d = fabsf(t.y - o_TerrHeight(g_terrain, &p));
        if (d > worst) worst = d;
        float fx = (t.x - originX) / sizeX * texW, fz = (t.z - originZ) / sizeZ * texH;
        int ix = (int)(g_lvlExact ? lroundf(fx) : floorf(fx)), iz = (int)(g_lvlExact ? lroundf(fz) : floorf(fz));
        const int span = g_lvlExact ? 1 : 2;
        for (int a = 0; a < span; ++a) for (int b = 0; b < span; ++b) {
            int cx = ix + a, cz = iz + b;
            if (cx < 1 || cz < 1 || cx >= (int)texW - 1 || cz >= (int)texH - 1) continue;
            auto& c = cells[((unsigned long long)cx << 32) | (unsigned)cz];
            c.first += t.y; ++c.second;
        }
    }
    Log("level: before open %.2f GB", GameMemGB());
    f_HmOpen(g_terrain);
    Log("level: after open %.2f GB", GameMemGB());
    for (auto& kv : cells) {
        int cx = (int)(kv.first >> 32), cz = (int)(kv.first & 0xffffffffu);
        float target = (float)(kv.second.first / kv.second.second);
        float lim = (target - originY) / scale;
        V3 q{ originX + cx * sizeX / texW, target, originZ + cz * sizeZ / texH };
        o_EdRL(g_terrain, &q, 0.2f, 0.3f, 1.0f, lim, false);     // brush smaller than a texel: exactly this one (inner must be > 0: the engine skips distance == inner)
        q = { originX + cx * sizeX / texW, target, originZ + cz * sizeZ / texH };
        o_EdRL(g_terrain, &q, 0.2f, 0.3f, -1.0f, lim, false);
    }
    Log("level: %d heightmap texels set", (int)cells.size());
    Log("level: before close %.2f GB", GameMemGB());
    f_HmClose(g_terrain);
    g_grassStale = true;
    Log("level: after close %.2f GB", GameMemGB());
    Log("level: edited %d points, height scale %.2f, worst gap before %.2f m", (int)g_lvlPts.size(), scale, worst);
    g_lvlStage = 1;
}

// ---- existing buildings / paths ----
// The game keeps its buildings in the engine's C3D_BUILDING manager and asks it for 2D bounding-box hits itself,
// so the same query tells the planner where something already stands.
static BldVoid_t o_BldRenderSel;
typedef void (*PathRefresh_t)(void*, void*, void*, unsigned, float, float);
static PathRefresh_t o_PathRefresh;
static void h_BldRenderSel(void* s) { if (g_bld != s) { g_bld = s; Log("buildings = %p", s); } o_BldRenderSel(s); }
// Trees: the engine's forest object is caught from its per-frame Refresh; planting goes through the exported
// C3D_FOREST::EditorAddCursorTreesSoviet(&pos, type name) - the call the game itself makes (exe 0x31745f in build
// 26898154) when it plants trees from its list. Type names come from EditorGetTypeIndexIdentifier.
// Strings the game shows (C3D_LANGUAGE::GetString by id): logged once each while DistrictPlanner.strlog exists - this
// is how the reason under the cursor (e.g. why a conveyor is refused) can be read
typedef wchar_t* (*GetStr_t)(void*, int);
static GetStr_t o_GetStr;
static wchar_t* h_GetStr(void* s, int id) {
    wchar_t* r = o_GetStr(s, id);
    static DWORD lastCheck = 0; static bool on = false;
    if (GetTickCount() - lastCheck > 1000) { lastCheck = GetTickCount(); on = GetFileAttributesW((GameDir() + L"DistrictPlanner.strlog").c_str()) != INVALID_FILE_ATTRIBUTES; }
    if (on && r) {
        static std::vector<int> seen; static std::mutex mx; std::lock_guard<std::mutex> l(mx);
        if (std::find(seen.begin(), seen.end(), id) == seen.end() && seen.size() < 3000) { seen.push_back(id); Log("STR %d %s", id, WideToUtf8(r).c_str()); }
    }
    return r;
}
typedef void (*ForestRefresh_t)(void*, void*, void*, unsigned, float, int, bool);
static ForestRefresh_t o_ForestRefresh; static void* g_forest = nullptr;
// Trees are planted from here, inside the forest's own per-frame Refresh on the render thread: planted from the game
// update thread they raced the renderer - both crash dumps of park builds (2026-11-28 08:29, 2026-11-29 05:18) are an
// access violation in C3D_FOREST::RenderHighModels (C3DDLL64+0x5f6d3). Jobs wait in g_treeQ; at most 24 per frame.
struct TreeJob { std::string type; V3 pos; size_t slot; };
static std::mutex g_treeMx; static std::deque<TreeJob> g_treeQ;
static int PlantTree(const char* type, V3 p);
static void TreeResult(size_t slot, int code);
// Where the trees stand (zone layer, user 2026-12-01): the engine keeps no list we can read, but its editor selection
// can count the selected trees round a point - the zone's box is selected once and split like a quadtree down to 3 m
// cells where the count is not zero; done here, in the forest's own Refresh (render thread), then unselected.
typedef void (*ForestSel_t)(void*, V3*, V3*);
typedef int (*ForestAround_t)(void*, V3*, float);
typedef void (*ForestUnsel_t)(void*);
FARPROC C3D(const char* n);
static bool SafeSel(ForestSel_t f, void* o, V3* a, V3* b) { __try { f(o, a, b); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static int SafeAround(ForestAround_t f, void* o, V3* c, float r) { __try { return f(o, c, r); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1000; } }
static void SafeUnsel(ForestUnsel_t f, void* o) { __try { f(o); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
static std::mutex g_tsMx; static bool g_tsReq = false, g_tsDone = false; static V3 g_tsMin{}, g_tsMax{}; static std::vector<V3> g_tsOut;
static int TreeScanNow(void* f, V3 mn, V3 mx, std::vector<V3>& out) {
    auto sel = (ForestSel_t)C3D("?EditorSelectTrees@C3D_FOREST@@QEAAXVC3DVECTOR3@@0@Z");
    auto around = (ForestAround_t)C3D("?EditorSelectedTreesNumberAroundPoint@C3D_FOREST@@QEAAHVC3DVECTOR3@@M@Z");
    auto unsel = (ForestUnsel_t)C3D("?EditorUnselectTrees@C3D_FOREST@@QEAAXXZ");
    if (!sel || !around || !unsel) return -1;
    int calls = 0;
    {
        V3 a{ mn.x, -1000, mn.z }, b{ mx.x, 5000, mx.z }; if (!SafeSel(sel, f, &a, &b)) return -2;
        std::vector<std::array<float, 3>> st;                         // x0, z0, size
        const float S = 32;
        for (float x = mn.x; x < mx.x; x += S) for (float z = mn.z; z < mx.z; z += S) st.push_back({ x, z, S });
        while (!st.empty() && calls < 60000) {
            auto q = st.back(); st.pop_back();
            V3 c{ q[0] + q[2] / 2, 0, q[1] + q[2] / 2 }; c.y = TerrainHeight(c.x, c.z);
            ++calls; int na = SafeAround(around, f, &c, q[2] * 0.71f); if (na == -1000) { SafeUnsel(unsel, f); return -3; } if (na <= 0) continue;
            if (q[2] <= 3.01f) { out.push_back(c); continue; }
            float h = q[2] / 2; for (int k = 0; k < 4; ++k) st.push_back({ q[0] + (k & 1) * h, q[1] + (k >> 1) * h, h });
        }
        SafeUnsel(unsel, f);
    }
    return calls;
}
// Trees removed by the forest's editor: each box selected and its trees deleted (EditorDeleteSelectedTrees), on the
// render thread in the forest's Refresh - no mouse, any size (user, 2026-12-01: trees of a zone larger than the screen
// stayed: the mouse brush could not run)
typedef void (*ForestDel_t)(void*);
static std::vector<std::pair<V3, V3>> g_tdBoxes; static bool g_tdReq = false, g_tdDone = false; static int g_tdCount = 0;
static void SafeDel(ForestDel_t f, void* o) { __try { f(o); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
static int TreeDeleteNow(void* f, const std::vector<std::pair<V3, V3>>& boxes) {
    auto sel = (ForestSel_t)C3D("?EditorSelectTrees@C3D_FOREST@@QEAAXVC3DVECTOR3@@0@Z");
    auto around = (ForestAround_t)C3D("?EditorSelectedTreesNumberAroundPoint@C3D_FOREST@@QEAAHVC3DVECTOR3@@M@Z");
    auto unsel = (ForestUnsel_t)C3D("?EditorUnselectTrees@C3D_FOREST@@QEAAXXZ");
    auto del = (ForestDel_t)C3D("?EditorDeleteSelectedTrees@C3D_FOREST@@QEAAXXZ");
    if (!sel || !around || !unsel || !del) return -1;
    int n = 0;
    for (auto& b : boxes) {
        SafeUnsel(unsel, f);
        V3 a{ b.first.x, -1000, b.first.z }, c{ b.second.x, 5000, b.second.z };
        if (!SafeSel(sel, f, &a, &c)) return -2;
        V3 m{ (a.x + c.x) / 2, TerrainHeight((a.x + c.x) / 2, (a.z + c.z) / 2), (a.z + c.z) / 2 };
        int k = SafeAround(around, f, &m, hypotf(c.x - a.x, c.z - a.z)); if (k > 0) { n += k; SafeDel(del, f); }
    }
    SafeUnsel(unsel, f);
    return n;
}
void RequestTreeDelete(const std::vector<std::pair<V3, V3>>& boxes) { std::lock_guard<std::mutex> l(g_tsMx); g_tdBoxes = boxes; g_tdReq = true; g_tdDone = false; g_treeCut = GetTickCount() | 1; }
bool TreeDeleteDone(int* count) { std::lock_guard<std::mutex> l(g_tsMx); if (!g_tdDone) return false; if (count) *count = g_tdCount; g_tdDone = false; return true; }
void RequestTreeScan(V3 mn, V3 mx) { std::lock_guard<std::mutex> l(g_tsMx); g_tsMin = mn; g_tsMax = mx; g_tsReq = true; }
bool TakeTreeScan(std::vector<V3>& out) { std::lock_guard<std::mutex> l(g_tsMx); if (!g_tsDone) return false; out.swap(g_tsOut); g_tsOut.clear(); g_tsDone = false; return true; }
// Grass is kept in boxes generated from the ground as it was: after levelling it hung in the air (user 2026-12-13). Every
// box freed (the engine's own call, under the grass's own lock) is generated again from the new ground. C3D_GRASS: boxes
// of 0x30 bytes at [this, this + 8), its CRITICAL_SECTION at +0x88 (both engines).
typedef void (*GrassRefresh_t)(void*, void*, unsigned, void*, float);
typedef void (*GrassFree_t)(void*, void*);
static GrassRefresh_t o_GrassRefresh;
static void RegrowGrass(void* g) {
    auto f = (GrassFree_t)C3D("?FreeGrassBox@C3D_GRASS@@AEAAXPEAUGRASSBOX@1@@Z");
    BYTE* b = *(BYTE**)g; BYTE* e = *(BYTE**)((BYTE*)g + 8);
    if (!f || !b || e < b || (e - b) % 0x30 || (e - b) / 0x30 > 100000) { Log("grass: unexpected layout, left as it is"); return; }
    CRITICAL_SECTION* cs = (CRITICAL_SECTION*)((BYTE*)g + 0x88);
    EnterCriticalSection(cs);
    int n = 0; for (; b < e; b += 0x30, ++n) f(g, b);
    LeaveCriticalSection(cs);
    Log("grass: %d boxes freed to grow on the new ground", n);
}
static void h_GrassRefresh(void* s, void* list, unsigned n, void* cam, float a) { if (g_grassStale.exchange(false)) RegrowGrass(s); o_GrassRefresh(s, list, n, cam, a); }
static void h_ForestRefresh(void* s, void* cam, void* list, unsigned n, float a, int b, bool c) {
    if (g_forest != s) { g_forest = s; Log("forest = %p", s); }
    {   bool dq; std::vector<std::pair<V3, V3>> bx; { std::lock_guard<std::mutex> l(g_tsMx); dq = g_tdReq; g_tdReq = false; if (dq) bx.swap(g_tdBoxes); }
        if (dq) { DWORD t0 = GetTickCount(); int n = TreeDeleteNow(s, bx);
            g_treeCut = 0;
            Log("tree delete: %d boxes, %d trees removed, %u ms", (int)bx.size(), n, GetTickCount() - t0);
            std::lock_guard<std::mutex> l(g_tsMx); g_tdCount = n; g_tdDone = true; } }
    {   bool rq; V3 mn, mx; { std::lock_guard<std::mutex> l(g_tsMx); rq = g_tsReq; g_tsReq = false; mn = g_tsMin; mx = g_tsMax; }
        if (rq) { std::vector<V3> o; DWORD t0 = GetTickCount(); int calls = TreeScanNow(s, mn, mx, o);
            Log("tree scan %.0f %.0f .. %.0f %.0f: %d trees (3 m cells), %d calls, %u ms", mn.x, mn.z, mx.x, mx.z, (int)o.size(), calls, GetTickCount() - t0);
            std::lock_guard<std::mutex> l(g_tsMx); g_tsOut.swap(o); g_tsDone = true; } }
    for (int k = 0; k < 24; ++k) {
        TreeJob j;
        { std::lock_guard<std::mutex> l(g_treeMx); if (g_treeQ.empty()) break; j = g_treeQ.front(); g_treeQ.pop_front(); }
        int code = PlantTree(j.type.c_str(), j.pos);
        diag::Count("build.tree", code == 1);
        if (code != 1) { static int nl = 0; if (nl++ < 20) Log("tree '%s' at %.0f %.0f: %s (code %d)", j.type.c_str(), j.pos.x, j.pos.z, code == -100 ? "no forest object" : code == -300 ? "CRASH caught" : "refused", code); }
        TreeResult(j.slot, code);
    }
    o_ForestRefresh(s, cam, list, n, a, b, c);
}
typedef bool (*ForestAdd_t)(void*, V3*, const char*);
typedef unsigned (*ForestNum_t)(void*);
typedef char* (*ForestId_t)(void*, int);
FARPROC C3D(const char* n) { static HMODULE m = EngineModule(); return m ? GetProcAddress(m, n) : nullptr; }
static int TreeTypesRaw(char** out, int max) {
    auto num = (ForestNum_t)C3D("?EditorGetNumTypes@C3D_FOREST@@QEAAIXZ");
    auto id = (ForestId_t)C3D("?EditorGetTypeIndexIdentifier@C3D_FOREST@@QEAAPEADH@Z");
    if (!g_forest || !num || !id) return 0;
    __try { int n = (int)num(g_forest); if (n > max) n = max; for (int i = 0; i < n; ++i) out[i] = id(g_forest, i); return n; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
std::vector<std::string> TreeTypes() {
    char* raw[200] = {}; int n = TreeTypesRaw(raw, 200);
    if (n < 0) { diag::Fail("tree.types", "fault reading forest types"); n = 0; }
    std::vector<std::string> r;
    for (int i = 0; i < n; ++i) r.push_back(raw[i] ? raw[i] : "");
    return r;
}
static int PlantTree(const char* type, V3 p) {     // game thread
    auto add = (ForestAdd_t)C3D("?EditorAddCursorTreesSoviet@C3D_FOREST@@QEAA_NVC3DVECTOR3@@PEAD@Z");
    if (!g_forest || !add) return -100;
    p.y = TerrainHeight(p.x, p.z);
    char nm[64]; strncpy(nm, type, 63); nm[63] = 0;
    __try { return add(g_forest, &p, nm) ? 1 : 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return -300; }
}
static void h_PathRefresh(void* s, void* cam, void* list, unsigned n, float a, float b) { if (g_path != s) { g_path = s; Log("paths = %p", s); } o_PathRefresh(s, cam, list, n, a, b); }
typedef bool (*BldHit_t)(void*, V3*, int, int);
typedef bool (*PathHit_t)(void*, V3*, void**, bool);
int Occupied(float x, float z) {
    static BldHit_t f_bld; static PathHit_t f_path; static bool looked = false;
    if (!looked) {
        looked = true;
        HMODULE c3d = EngineModule();
        f_bld = (BldHit_t)GetProcAddress(c3d, "?Collision2DBBoxIgnore@C3D_BUILDING@@QEAA_NVC3DVECTOR3@@HH@Z");
        f_path = (PathHit_t)GetProcAddress(c3d, "?Collision@C3D_PATH@@QEAA_NVC3DVECTOR3@@PEAPEAX_N@Z");
    }
    int r = 0;
    if (g_bld && f_bld) { V3 p{ x, TerrainHeight(x, z), z }; if (f_bld(g_bld, &p, -1, -1)) r |= 1; }
    if (g_path && f_path) { V3 p{ x, TerrainHeight(x, z), z }; void* frag = nullptr; if (f_path(g_path, &p, &frag, false)) r |= 2; }
    return r;
}
bool OccupancyReady() { return g_bld != nullptr; }

bool CursorActive() { return GetTickCount() - g_rotTick < 500; }      // the game is showing a building to place
float CursorRot() { return g_lastRot; }
// Building picked last in the game's build menu (ini name) and when; empty if nothing was picked since the map loaded.
std::string SelectedType(DWORD* tick) {
    if (tick) *tick = g_typeTick;
    return g_typeTick ? std::string(g_lastTypeName) : std::string();
}
std::string CursorTypeName() { return SelectedType(nullptr); }
// Scripted clicks for the game's line tools (footpaths, roads): each step moves the fake mouse to a world point,
// waits, and optionally presses the left or right button during its last frames.
struct ScriptStep { V3 pos; int action; int frames; };
static std::vector<ScriptStep> g_scr;
static size_t g_scrIdx = 0; static int g_scrTicks = 0;
static HWND g_scrWnd = nullptr; static bool g_scrBtn = false;
static bool Spoof() { return g_abActive && g_abMode == 0; }
static void ScriptButton(bool down) {
    if (down == g_scrBtn) return;
    g_scrBtn = down;
    INPUT in{}; in.type = INPUT_MOUSE; in.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
    SendInput(1, &in, sizeof(in));
}
static void ScriptEnd(const char* why) {
    ScriptButton(false);
    g_abActive = false; g_abClick = g_abRClick = false;
    Log("script: %s, %d lines drawn, %d steps left", why, (int)g_abDone, (int)g_abLeft);
}
// The game's line tools (roads, footpaths) only react to a real press-drag-release: the game reads the mouse on
// two threads and treats a faked hold as a camera drag. So the script moves the real cursor and holds the real
// button; Esc or switching to another window stops it.
static void ScriptTick() {
    std::lock_guard<std::mutex> l(g_abMx);
    if (!g_abActive) return;
    if (g_scrIdx >= g_scr.size()) { ScriptEnd("finished"); return; }
    if (GetForegroundWindow() != g_scrWnd) { ++g_abFailed; ScriptEnd("the game lost focus, stopped"); return; }
    if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) { ScriptEnd("stopped with Esc"); return; }
    const ScriptStep& st = g_scr[g_scrIdx];
    float sx, sy;
    if (!WorldToScreen({ st.pos.x, TerrainHeight(st.pos.x, st.pos.z), st.pos.z }, g_abW, g_abH, sx, sy) ||
        sx < 60 || sy < 70 || sx > g_abW - 60 || sy > g_abH - 190) {
        ++g_abFailed; ScriptEnd("a point is off screen or under the game HUD, stopped"); return;
    }
    POINT pt{ (LONG)(sx + 0.5f), (LONG)(sy + 0.5f) };
    ClientToScreen(g_scrWnd, &pt);
    SetCursorPos(pt.x + (g_scrTicks & 1), pt.y);       // the one-pixel wobble keeps "mouse moved" events coming
    ++g_scrTicks;
    ScriptButton(st.action == 3 && g_scrTicks > 2);
    if (g_scrTicks >= st.frames) {
        bool held = st.action == 3 && g_scrIdx + 1 < g_scr.size() && g_scr[g_scrIdx + 1].action == 3;   // drag goes on
        if (st.action == 3 && !held) ++g_abDone;
        if (!held) ScriptButton(false);
        ++g_scrIdx; g_scrTicks = held ? 3 : 0;
        g_abLeft = (int)(g_scr.size() - g_scrIdx);
    }
}
void StartScript(const std::vector<V3>& pos, const std::vector<int>& action, const std::vector<int>& frames, float sw, float sh) {
    std::lock_guard<std::mutex> l(g_abMx);
    g_scr.clear();
    for (size_t i = 0; i < pos.size(); ++i) g_scr.push_back({ pos[i], action[i], frames[i] });
    g_scrIdx = 0; g_scrTicks = 0; g_abClick = g_abRClick = false; g_abAxis = 0;
    g_abDone = 0; g_abFailed = 0; g_abLeft = (int)g_scr.size(); g_abW = sw; g_abH = sh;
    if (g_scr.empty()) return;
    Log("script: %d steps", (int)g_scr.size());
    g_scrWnd = GetForegroundWindow(); g_scrBtn = false;
    g_abMode = 1; g_abActive = true;
}
void StartAutoBuild(const std::vector<V3>& pos, const std::vector<float>& rot, float sw, float sh) {
    g_abMode = 0;
    std::lock_guard<std::mutex> l(g_abMx);
    g_abJobs.clear();
    for (size_t i = 0; i < pos.size(); ++i) g_abJobs.push_back({ pos[i], rot[i] });
    g_abIdx = 0; g_abPhase = 10; g_abTicks = 0; g_abStable = 0; g_abRotTries = 0; g_abRetry = 0; g_abAxis = 0; g_abClick = false;
    g_abDone = 0; g_abFailed = 0; g_abLeft = (int)g_abJobs.size(); g_abW = sw; g_abH = sh;
    if (g_abJobs.empty()) return;
    g_abAim = g_abJobs[0].pos;
    Log("autobuild: %d targets, cursor type %d '%s'", (int)g_abJobs.size(), g_curType, CursorTypeName().c_str());
    g_abActive = true;
}
bool ScriptActive() { return g_abActive && g_abMode == 1; }
void StopAutoBuild() { if (g_abActive && g_abMode == 1) ScriptButton(false); g_abActive = false; g_abClick = false; g_abRClick = false; g_abAxis = 0; }
bool AutoBuildActive() {
    return g_abActive;
}
void AutoBuildStats(int& done, int& failed, int& left) { done = g_abDone; failed = g_abFailed; left = g_abLeft; }

// Diagnostics / feedback: what the game asks the building manager about while a building is being placed.
typedef int   (*RotStep_t)(void*, float);
typedef void* (*RotMat_t)(void*, void*, int);
typedef int   (*TypeIdx_t)(void*, char*);
typedef void* (*TypeByName_t)(void*, char*, bool);
typedef void* (*TypeByIdx_t)(void*, int);
static RotStep_t o_RotStep; static RotMat_t o_RotMat; static TypeIdx_t o_TypeIdx, o_TypeIdxNoLog;
static TypeByName_t o_TypeByName; static TypeByIdx_t o_TypeByIdx;
static std::atomic<int> g_nRotStep{ 0 }, g_nRotMat{ 0 }, g_nTypeIdx{ 0 }, g_nTypeName{ 0 }, g_nTypeByIdx{ 0 };
static std::atomic<int> g_lastStep{ -1 }, g_lastStepFromRot{ -1 }, g_lastTypeIdx{ -1 };
static int h_RotStep(void* s, float rot) { int r = o_RotStep(s, rot); g_rotTick = GetTickCount(); g_lastRot = rot; g_lastStepFromRot = r; ++g_nRotStep; return r; }
static void* h_RotMat(void* s, void* out, int step) { g_lastStep = step; ++g_nRotMat; return o_RotMat(s, out, step); }
static int h_TypeIdx(void* s, char* n) { int r = o_TypeIdx(s, n); g_typeTick = GetTickCount(); if (n) strncpy(g_lastTypeName, n, 95); g_lastTypeIdx = r; ++g_nTypeIdx; return r; }
static int h_TypeIdxNoLog(void* s, char* n) { int r = o_TypeIdxNoLog(s, n); g_typeTick = GetTickCount(); if (n) strncpy(g_lastTypeName, n, 95); g_lastTypeIdx = r; ++g_nTypeIdx; return r; }
static void* h_TypeByName(void* s, char* n, bool b) { if (n) strncpy(g_lastTypeName, n, 95); ++g_nTypeName; return o_TypeByName(s, n, b); }
static void* h_TypeByIdx(void* s, int i) { g_lastTypeIdx = i; ++g_nTypeByIdx; return o_TypeByIdx(s, i); }

struct IatHook { const char* name; void* hook; void** orig; };

// ---------------------------------------------------------------------------------------------------------
// Direct calls into SOVIET64.exe, learnt from the game's own "copy area / paste area" tool (paste = function
// at RVA 0x2168F0). Paste places a copied building by pointing the build tool at it and calling the building
// tool's update function with "place without a click"; we do the same for the buildings of the plan.
// The addresses are for game build 1.1.1.13 only and are checked before use.
namespace gx {
static BYTE* Base() { return (BYTE*)GetModuleHandleW(nullptr); }
// Addresses differ between game builds. Function RVAs and the offsets of fields in the game object G are listed for
// 1.1.1.13 (the build the mod was written on, SizeOfImage 0xa9d000) and the 2026-11-25 Steam update (Steam build
// 26898154, SizeOfImage 0xae9000). The code everywhere uses the 1.1.1.13 numbers; R() and F() translate them.
// How the 2026-11-25 numbers were found is in docs/internals.md ("Порт на сборку 26898154").
struct FnMap { DWORD oldRva, newRva; };
struct FieldShift { int from, shift; };       // fields of G at offset >= from move by shift (pieces, ascending)
struct GameBuild {
    const char* name; DWORD sizeOfImage, gRva;
    const FnMap* fns; int nFns;
    const FieldShift* fields; int nFields;
};
static const FnMap kFns26898154[] = {
    { 0x2bad60, 0x2d77c0 },   // building tool update
    { 0x21ba40, 0x236b20 },   // line snap dispatcher
    { 0x3d4a80, 0x3f3ba0 },   // footpath snap
    { 0x3c4790, 0x3e38b0 },   // road snap
    { 0x3b8b20, 0x3d7c40 },   // wire snap (comments only)
    { 0x3bce90, 0x3dbfb0 },   // line capacity (leaf function, no .pdata entry)
    { 0x4fbfd0, 0x522630 },   // line start
    { 0x4fca80, 0x5230e0 },   // line update
    { 0x518a10, 0x53f070 },   // line commit
    { 0x520530, 0x547ad0 },   // line cancel
};
static const FieldShift kFields26898154[] = {
    { 0x0, 0x28 },            // (only the living x2 flag G+0x5c4 is used here, debug log only; NOT verified)
    { 0xe00, 0x28 },          // camera G+0xe3c / +0xe48 -> 0xe64 / 0xe70 (live: position vec3 copies), darkness G+0xe74 (debug only, not verified)
    { 0xf00, 0x30 },          // cursor G+0xf6c, rotation G+0xf94 (building tool code + live)
    { 0xd000, 0xa0 },         // tool vector, current tool, snap objects, network managers, result code
    { 0x11b00, 0xb0 },        // vector of all buildings (exe 0x9e6a18 = G+0x11b08; live: element +0x318 = type name)
    { 0x11d00, 0xb8 },        // mirror flag, snap candidate list, pollution grid (G+0x120a8; live: 20000 m, 100 cells)
};
// The DirectX 11.0 game (SOVIET.exe, Steam build 26953348) is another binary of the same sources: VS2012, engine
// C3DDLL.dll, same layout of G and of the game's objects. Code and data addresses of the 26898154 build -> its own,
// matched function by function against both executables (docs/internals.md "DirectX 11.0").
static const FnMap kDx110[] = {
    // placing and lines
    { 0x2d77c0, 0x4706c0 }, { 0x236b20, 0x21e3a0 }, { 0x3f3ba0, 0x58b320 }, { 0x3e38b0, 0x57a330 }, { 0x3d7c40, 0x56df90 },
    { 0x3dbfb0, 0x571f90 }, { 0x522630, 0x653450 }, { 0x5230e0, 0x653ea0 }, { 0x53f070, 0x670bf0 }, { 0x547ad0, 0x6799f0 },
    // demolition, people, settings
    { 0x181190, 0xf0820 }, { 0x1824fb, 0xf1953 }, { 0x1719a0, 0xe0f10 }, { 0x150420, 0xbc1b0 }, { 0x877490, 0x3f1030 },
    { 0x355dd0, 0x4f22e0 }, { 0x17b600, 0xeb0e0 },
    // line pieces, rail signals
    { 0x56abb0, 0x6a1a50 }, { 0x43d580, 0x5d71f0 }, { 0x43e680, 0x5d84a0 }, { 0x546bb0, 0x678af0 }, { 0x569980, 0x6a0720 },
    { 0x563320, 0x699800 }, { 0x519f60, 0x64ae00 }, { 0x563b40, 0x69a1d0 },
    // traffic
    { 0x43eab0, 0x5d88c0 }, { 0x43f3e0, 0x5d94d0 }, { 0x43c2e0, 0x5d5c60 }, { 0x43c3e0, 0x5d5d50 }, { 0x5639d0, 0x69a080 },
    { 0x567cf0, 0x69e6e0 }, { 0x545fd0, 0x677f80 }, { 0x578570, 0x6b05f0 }, { 0x569160, 0x6a0000 }, { 0x6f1920, 0x741340 },
    { 0x59f970, 0x2df9e0 }, { 0x5a0500, 0x2e0600 }, { 0x5a6b60, 0x2e6450 }, { 0x6d9850, 0x727bd0 }, { 0x6d8ec0, 0x7270d0 },
    { 0x6e18c0, 0x72fdb0 }, { 0x6e3de0, 0x732560 }, { 0x1051c0, 0x8d6b0 }, { 0x105300, 0x8d7f0 }, { 0x5aa0a0, 0x2e9ea0 },
    { 0x5a8900, 0x2e8790 }, { 0x5ab660, 0x2ebb10 },
    // data: the click flag, the vehicle lists (inside G)
    { 0xa9ef51, 0xaf4dd1 }, { 0xa317e8, 0xac4768 }, { 0xa31800, 0xac4780 }, { 0xa31808, 0xac4788 },
};
static const GameBuild kBuilds[] = {
    { "1.1.1.13", 0xa9d000, 0x9d4f10, nullptr, 0, nullptr, 0 },
    { "Steam build 26898154 (2026-11-25)", 0xae9000, 0xa1ef20, kFns26898154, (int)(sizeof(kFns26898154) / sizeof(kFns26898154[0])),
      kFields26898154, (int)(sizeof(kFields26898154) / sizeof(kFields26898154[0])) },
    { "Steam build 26953348, DirectX 11.0", 0xb44000, 0xab1ea0, kFns26898154, (int)(sizeof(kFns26898154) / sizeof(kFns26898154[0])),
      kFields26898154, (int)(sizeof(kFields26898154) / sizeof(kFields26898154[0])) },
};
static const GameBuild* Build() {
    static const GameBuild* g = (const GameBuild*)-1;
    if (g == (const GameBuild*)-1) {
        g = nullptr;
        BYTE* b = Base();
        auto* nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
        for (auto& k : kBuilds) if (k.sizeOfImage == nt->OptionalHeader.SizeOfImage) g = &k;
    }
    return g;
}
static DWORD R(DWORD oldRva) {              // function RVA of the running build
    const GameBuild* g = Build();
    if (g) for (int i = 0; i < g->nFns; ++i) if (g->fns[i].oldRva == oldRva) return g->fns[i].newRva;
    return oldRva;
}
static int F(int oldOff) {                  // field offset in G of the running build
    const GameBuild* g = Build(); int sh = 0;
    if (g) for (int i = 0; i < g->nFields; ++i) if (oldOff >= g->fields[i].from) sh = g->fields[i].shift;
    return oldOff + sh;
}
static bool NewBuild() { const GameBuild* g = Build(); return g && g->fns; }       // 26898154 and later, both DirectX
static bool Dx110() { const GameBuild* g = Build(); return g && g->sizeOfImage == 0xb44000; }
// an exe address given for the 26898154 build (or 1.1.1.13, through R()) in the running build
static BYTE* At(DWORD rva) {
    if (!Dx110()) return Base() + rva;
    if (rva == 0x890c14) return (BYTE*)GetProcAddress(GetModuleHandleW(L"msvcr110.dll"), "??2@YAPEAX_K@Z");   // operator new
    for (auto& m : kDx110) if (m.oldRva == rva) return Base() + m.newRva;
    Log("no DirectX 11.0 address for 0x%lx", rva);
    return Base();      // the PE header is not executable: the call faults inside its __try instead of running wrong code
}
// a building's connection records (from +0xa10): 0x30 bytes in 1.1.1.13, 0x60 in build 26898154 (net report 2026-11-28:
// every second 0x30 block was a zero record with kind garbage); kind 0 road, 2 pedestrian, 8 power low, 19 water, 20 sewage
// the game's building demolition (script command Building_Demolish 11012 -> exe 0x181190(G, building, 1, 1, 0, 0, 0))
typedef void (*Demolish_t)(BYTE*, BYTE*, bool, bool, bool, bool, bool);
static BYTE* Game();
static bool DemolishRaw(BYTE* bl) { __try { ((Demolish_t)(At(0x181190)))(Game(), bl, true, true, false, false, false); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
// the game's own building removal (finishes the building at once: vehicles, network links, node, list entry): exe 0x1719a0(G, building, 1e-5f, false) (build 26898154)
typedef void (*Remove_t)(BYTE*, BYTE*, float, bool);
static bool DestroyRaw(BYTE* bl, bool fl = false, float ft = 1e-5f) { __try { ((Remove_t)(At(0x1719a0)))(Game(), bl, ft, fl); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
typedef void (*ProcQ_t)(BYTE*);
static bool ProcessQueueRaw() { __try { ((ProcQ_t)(At(0x150420)))(Game()); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static int CS() { return NewBuild() ? 0x60 : 0x30; }
static BYTE* Game() { const GameBuild* g = Build(); return Base() + (g ? g->gRva : 0x9d4f10); }   // the game state object (a global)
static const BYTE kSigBuild[16] = { 0x40,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8d,0xac };
// prologues the detours / calls rely on (first bytes of start, update, commit) - same in both builds
static const BYTE kSigStart[5]  = { 0x48,0x89,0x5c,0x24,0x08 };
static const BYTE kSigCommit[5] = { 0x48,0x8b,0xc4,0x55,0x41 };
static bool Supported() {
    static int ok = -1;
    if (ok < 0) {
        BYTE* b = Base();
        auto* nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
        const GameBuild* g = Build();
        ok = g && memcmp(At(R(0x2bad60)), kSigBuild, 16) == 0 && memcmp(At(R(0x4fca80)), kSigBuild, 16) == 0 &&
             memcmp(At(R(0x4fbfd0)), kSigStart, 5) == 0 && memcmp(At(R(0x518a10)), kSigCommit, 5) == 0;
        Log("direct build calls: %s (game %s, SizeOfImage 0x%lx)", ok ? "available" : "this game build is not supported",
            g ? g->name : "unknown", (unsigned long)nt->OptionalHeader.SizeOfImage);
        if (!ok) diag::Fail("game.version", "game SizeOfImage 0x%lx (%s): no address table / signature mismatch - direct build calls off",
                            (unsigned long)nt->OptionalHeader.SizeOfImage, g ? g->name : "unknown build");
        else diag::Count("game.version", true);
    }
    return ok == 1;
}
// building tool update: (game, type name, force place, place if the spot is valid, unused, rotation step, 0, 0)
typedef void (*BuildTool_t)(void*, const char*, unsigned char, unsigned char, UINT64, int, unsigned char, unsigned char);
// tools: vector at game+0xd280 of 0x2d0-byte records, the name is at the start of a record
static const char* FindTool(const char* name, void** tool) {
    BYTE* G = Game();
    BYTE* b = *(BYTE**)(G + F(0xd280)); BYTE* e = *(BYTE**)(G + F(0xd288));
    for (; b && b < e; b += 0x2d0) if (_stricmp((const char*)b, name) == 0) { *tool = b; return (const char*)b; }
    return nullptr;
}
static void DumpTools() {
    BYTE* G = Game();
    BYTE* b = *(BYTE**)(G + F(0xd280)); BYTE* e = *(BYTE**)(G + F(0xd288));
    int n = 0, shown = 0;
    for (; b && b < e; b += 0x2d0, ++n) {
        const char* nm = (const char*)b;
        if (shown < 150 && (strstr(nm, "road") || strstr(nm, "pedestrian") || strstr(nm, "pipe") || strstr(nm, "eletric") || strstr(nm, "heating") || strstr(nm, "sewage"))) {
            ++shown;
            const int* f = (const int*)(b + 0x40);
            Log("TOOL %d '%s' | %d %d %d %d %d %d %d %d %d %d %d %d", n, nm, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], f[10], f[11]);
        }
    }
    Log("tools in the game: %d", n);
}
static int PlaceRaw(const char* nm, void* tool, const V3& pos, float rot, int step, bool mirror = false) {
    BYTE* G = Game();
    V3 sp = *(V3*)(G + F(0xf6c)); float sr = *(float*)(G + F(0xf94)); void* st = *(void**)(G + F(0xd428)); BYTE sm = G[F(0x11db0)];
    int code = -200;
    __try {
        *(V3*)(G + F(0xf6c)) = pos; *(float*)(G + F(0xf94)) = rot; G[F(0x11db0)] = mirror ? 1 : 0; *(void**)(G + F(0xd428)) = tool;
        ((BuildTool_t)(At(R(0x2bad60))))(G, nm, 0, 1, 0, step, 0, 0);
        code = *(int*)(G + F(0x11a10));
    } __except (EXCEPTION_EXECUTE_HANDLER) { code = -300; }
    *(V3*)(G + F(0xf6c)) = sp; *(float*)(G + F(0xf94)) = sr; *(void**)(G + F(0xd428)) = st; G[F(0x11db0)] = sm;
    return code;
}

// A piece of road / footpath / pipe the way paste does it: snap the point like the cursor would (this is what
// catches building connections and existing ends), start, update to the end point, commit if a preview exists.
// Where a caught fault happened, for the log (module + offset), so a refused call can be looked up in the disassembly.
static int CrashInfo(EXCEPTION_POINTERS* ep, const char* what, int stage) {
    { char at[64]; snprintf(at, sizeof(at), "code %08lx", ep->ExceptionRecord->ExceptionCode); diag::Fail("game.line.fault", "%s stage %d %s", what, stage, at); }
    static int n = 0;
    if (n++ < 12) {
        void* a = ep->ExceptionRecord->ExceptionAddress; HMODULE mod = nullptr; char nm[MAX_PATH] = "?";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)a, &mod) && mod) GetModuleFileNameA(mod, nm, MAX_PATH);
        const char* base = strrchr(nm, '\\');
        Log("FAULT in %s stage %d: code %08lx at %s+0x%llx, touching %p", what, stage, ep->ExceptionRecord->ExceptionCode, base ? base + 1 : nm,
            (unsigned long long)((BYTE*)a - (BYTE*)mod), ep->ExceptionRecord->NumberParameters > 1 ? (void*)ep->ExceptionRecord->ExceptionInformation[1] : nullptr);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}
typedef void (*Snap_t)(void*, void*, int, int);
// footpath snap itself (the dispatcher 0x21ba40 calls it with r8b = 0); the game's own building tool calls it with
// r8b = 1 when it links an entrance to a nearby footpath, which also catches the middle of a footpath piece
typedef void (*PathSnap_t)(void*, int, unsigned char, UINT64, unsigned char, unsigned char);
int g_pathSnapMode = 1;
float g_sdxNow = 0, g_sdzNow = 0;   // the planned start heading of the current arc piece (0, 0: none)
float g_arcRNow = 0;           // the current arc piece's radius (mgr+0x48, set by the mouse wheel in the game's tool; 0: left as it is)
bool g_curveNow = false;       // the current line job is an arc: keep the start direction the game copies from the piece it attaches to
bool g_straightLines = true;   // set the start direction of every line piece (debug flag DistrictPlanner.straight 0/1)     // 0 = like the area paste (ends only), 1 = like the building tool (middle of pieces too)
// road snap itself (the dispatcher calls it with r8b = 0 and 1.0 at [rsp+0x38]); the building tool calls it with
// r8b = 1 (0x2bd2ce), which also catches the middle of a road piece - a driveway then makes a T-junction
typedef void (*RoadSnap_t)(void*, int, unsigned char, UINT64, unsigned char, unsigned char, unsigned char, float, unsigned char, unsigned char);
// The connection snaps look for buildings only in a candidate list at G+0x11dc0..0x11dc8 that the building update
// (0x139a70) refills every tick - the buildings in view. A line end at a building out of view (or not yet in the list)
// finds nothing. For the duration of a snap the list is replaced by the buildings standing near the point.
typedef V3* (*NodeVec2_t)(void*, V3*);
static BYTE* g_near[2048];
static int NearBuildings(const V3& p, float radius) {
    static NodeVec2_t gp = nullptr;
    if (!gp) gp = (NodeVec2_t)GetProcAddress(EngineModule(), "?GetPosition@C3D_NODE@@QEAA?AVC3DVECTOR3@@XZ");
    if (!gp) return 0;
    BYTE** v = *(BYTE***)(Game() + F(0x11b08)); BYTE** e = *(BYTE***)(Game() + F(0x11b10));
    int n = 0;
    for (BYTE** it = v; it && it < e && n < 2048; ++it) {
        if (!*it || !*(BYTE**)(*it + 0x318)) continue;
        V3 q{}; gp(*it + 0x320, &q);
        if (fabsf(q.x - p.x) < radius && fabsf(q.z - p.z) < radius) g_near[n++] = *it;
    }
    return n;
}
static void SnapNear(BYTE* G, void* m, int mgrOffset, int type, int sub);
static bool g_noRoadSnap = false;     // road end not snapped (set per end below)
static bool g_noSnapA = false, g_noSnapB = false, g_noHalves = false;   // the current road job: its start / end not snapped
static void SnapAt(BYTE* G, void* m, int mgrOffset, int type, int sub) {
    if (mgrOffset == 0xf7a0 && g_noRoadSnap) return;
    if (mgrOffset == 0xf968 && g_pathSnapMode == 1) ((PathSnap_t)(At(R(0x3d4a80))))(G, 0, 1, 0, 0, 0);
    else if (mgrOffset == 0xf7a0 && g_pathSnapMode == 1) ((RoadSnap_t)(At(R(0x3c4790))))(G, 0, 1, 0, 0, 0, 0, 1.0f, 0, 0);
    else ((Snap_t)(At(R(0x21ba40))))(G, m, type, sub);
}
static void SnapNearRaw(BYTE* G, void* m, int mgrOffset, int type, int sub);
// A snap may pull an end several metres onto something else (a pavement end onto the street axis, a driveway corner
// back onto the building). An end is accepted only where the plan put it: moved by at most 1.5 m; otherwise the point
// stays and what the snap attached is cleared.
static size_t NetSize(void* m) {
    static const int offs[] = { 0x260, 0x278, 0x298, 0x2b0, 0x2d0 };
    size_t n = 0;
    for (int o : offs) { BYTE* b = *(BYTE**)((BYTE*)m + o); BYTE* e = *(BYTE**)((BYTE*)m + o + 8); if (b && e > b) n += (size_t)(e - b) / 8; }
    return n;
}
static void SnapNear(BYTE* G, void* m, int mgrOffset, int type, int sub) {
    V3 want = *(V3*)(G + F(0xf6c));
    SnapNearRaw(G, m, mgrOffset, type, sub);
    V3 got = *(V3*)(G + F(0xf6c));
    // (not for footpaths: tried 2026-11-28 - the pieces no longer met each other and a park got 6 of 20 paths)
    // (rail: the second track 22 m beside a station was pulled onto the station's track end and refused, 2026-12-08)
    const float moved = fabsf(got.x - want.x) + fabsf(got.z - want.z);
    if ((mgrOffset == 0xf7a0 && moved > 1.5f) || (mgrOffset == 0xf908 && moved > 8.0f)) {
        *(V3*)(G + F(0xf6c)) = want;
        *(void**)(G + F(0xf648)) = nullptr; *(void**)(G + F(0xf650)) = nullptr; *(void**)(G + F(0xf680)) = nullptr;
        *(void**)(G + F(0xf690)) = nullptr; *(void**)(G + F(0xf6a0)) = nullptr;
        return;
    }
}
static void SnapNearRaw(BYTE* G, void* m, int mgrOffset, int type, int sub) {
    // by building origin: a big building's connection can be 90+ m from its origin (steel mill 175 m long, net report
    // 2026-11-28: its driveway was built to the exit but not attached), so the square is 200 m
    int n = NearBuildings(*(V3*)(G + F(0xf6c)), mgrOffset == 0xf7a0 ? 200.0f : 80.0f);   // 200 for footpaths: the park build crashed (test 2026-11-28)
    BYTE** lst = (BYTE**)(G + F(0x11dc0));
    BYTE* save0 = lst[0]; BYTE* save1 = lst[1]; BYTE* save2 = lst[2];
    if (n > 0) { lst[0] = (BYTE*)g_near; lst[1] = (BYTE*)(g_near + n); lst[2] = (BYTE*)(g_near + n); }
    if (mgrOffset == 0xfa20 || mgrOffset == 0xfa18) {   // what the wire snap (0x3b8b20) checks: +0x5d0 == 0, conn kind 8 free (+0x28 == 0)
        static int nl = 0;
        V3 p = *(V3*)(G + F(0xf6c));
        for (int i = 0; i < n && nl < 60; ++i) {
            BYTE* b = g_near[i]; char kinds[160] = ""; int len = 0;
            __try {
                BYTE* c0 = *(BYTE**)(b + 0xa10); BYTE* c1 = *(BYTE**)(b + 0xa18);
                for (BYTE* c = c0; c && c < c1 && len < 140; c += gx::CS()) {
                    V3 cp = *(V3*)(c + 8);
                    if (fabsf(cp.x - p.x) < 25 && fabsf(cp.z - p.z) < 25) len += snprintf(kinds + len, sizeof(kinds) - len, " k%d%s(%.0f,%.0f)", *(int*)c, *(void**)(c + 0x28) ? "used" : "", cp.x, cp.z);
                }
                if (len) { ++nl; Log("WIRESNAP at %.0f %.0f: bld '%s' +5d0 %p +ea8 %d conns:%s", p.x, p.z, *(char**)(b + 0x318), *(void**)(b + 0x5d0), (int)b[0xea8], kinds); }
            } __except (1) {}
        }
    }
    __try { SnapAt(G, m, mgrOffset, type, sub); } __finally { lst[0] = save0; lst[1] = save1; lst[2] = save2; }
}
typedef void* (*PStart_t)(void*, V3*, UINT64, unsigned char, int, UINT64, V3*);
typedef void* (*PUpdate_t)(void*, V3*, int, int, unsigned char, unsigned char, unsigned char, UINT64, unsigned char, unsigned char);
typedef void* (*PCommit_t)(void*, UINT64, UINT64, UINT64, unsigned char, unsigned char, unsigned char);
typedef void* (*PCancel_t)(void*);
static bool g_probe = false; static int g_probeLog = 0;
static std::vector<V3> g_wirePoles;   // poles the mod stood in this game session (lines keep 6 m apart)          // LineRaw1 only tests the piece (preview validity) and cancels it
static void DumpPrev(int r, int mgr, const BYTE* p, size_t n) {
    FILE* f = _wfopen((GameDir() + L"DistrictPlanner.prevdump").c_str(), L"ab");
    if (f) { int hdr[2] = { r, mgr }; fwrite(hdr, 4, 2, f); fwrite(p, 1, n, f); fclose(f); }
}
// The game tests a new road / rail piece against the pieces on the manager's visible list (+0xaa0, what the camera
// sees, rebuilt every frame). With the view tilted, a line 22 m nearer the camera got in the way and the whole parallel
// road, and stretches of track, were refused (in game 2026-12-07; the same pieces build looking straight down). A refused
// piece is tried once more with the list cut for the call: roads keep the pieces within 12 m (joins, real crossings),
// rail none (even the track's own previous piece got in the way); then the list is put back.
static bool g_blind = false;
static BYTE* g_visSave[16384]; static size_t g_visN = 0;

static float SegDist2D(const V3& p, const V3& a, const V3& b) {
    const float dx = b.x - a.x, dz = b.z - a.z, l2 = dx * dx + dz * dz;
    const float t = l2 > 1e-6f ? std::clamp(((p.x - a.x) * dx + (p.z - a.z) * dz) / l2, 0.0f, 1.0f) : 0;
    return hypotf(p.x - a.x - dx * t, p.z - a.z - dz * t);
}
static bool PieceNear(BYTE* piece, const V3& a, const V3& b) {
    __try {
        BYTE* q = *(BYTE**)(piece + 8); BYTE* e = *(BYTE**)(piece + 0x10);
        BYTE* n0 = *(BYTE**)(piece + 0x20); BYTE* n1 = *(BYTE**)(piece + 0x28);
        const bool curve = q && e > q + 0x18;
        if (!curve && (!n0 || !n1)) return true;
        V3 u = curve ? *(V3*)q : *(V3*)(n0 + 4);
        for (BYTE* it = curve ? q + 0x18 : nullptr; ; it += 0x18) {
            const V3 v = curve ? *(V3*)it : *(V3*)(n1 + 4);
            if (SegDist2D(a, u, v) < 12 || SegDist2D(b, u, v) < 12 || SegDist2D(u, a, b) < 12 || SegDist2D(v, a, b) < 12) return true;
            if (!curve || it + 0x18 >= e) return false;
            u = v;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return true; }
}
static void VisNearOnly(void* m, const V3& a, const V3& b, bool none) {
    BYTE** v0 = *(BYTE***)((BYTE*)m + 0xaa0); BYTE** v1 = *(BYTE***)((BYTE*)m + 0xaa8);
    g_visN = 0; if (!v0 || v1 <= v0 || v1 - v0 > 16384) return;
    g_visN = v1 - v0; memcpy(g_visSave, v0, g_visN * sizeof(BYTE*));
    size_t k = 0; for (size_t i = 0; i < g_visN; ++i) if (!none && PieceNear(g_visSave[i], a, b)) v0[k++] = g_visSave[i];
    *(BYTE***)((BYTE*)m + 0xaa8) = v0 + k;
}
// The game attaches a new piece's start to a standing end only through the manager's VISIBLE list (+0xaa0, what the camera sees): a route
// far from the view found no object ("snap objs 0 0 0 0"), the start kept a stale direction (that of the last tunnel!) and every arc after
// an arc came out as another circle than the plan's (shapecheck 2026-12-14). Here the list is replaced for the call by the pieces of the
// manager within 12 m of the ends (flag file DistrictPlanner.visforce for A/B tests)
static BYTE* g_visForceBuf[4096]; static BYTE** g_visForceB = nullptr; static BYTE** g_visForceE = nullptr; static bool g_visForced = false;
static void VisForce(void* m, const V3& a, const V3& b) {
    BYTE** pb = *(BYTE***)((BYTE*)m + 0xaa0); BYTE** pe = *(BYTE***)((BYTE*)m + 0xaa8);
    BYTE** all0 = *(BYTE***)((BYTE*)m + 0x2b0); BYTE** all1 = *(BYTE***)((BYTE*)m + 0x2b8); if (!all0 || all1 <= all0 || all1 - all0 > 60000) return;
    size_t k = 0; for (BYTE** it = all0; it < all1 && k < 4096; ++it) if (*it && PieceNear(*it, a, b)) g_visForceBuf[k++] = *it;
    g_visForceB = pb; g_visForceE = pe; g_visForced = true;
    *(BYTE***)((BYTE*)m + 0xaa0) = g_visForceBuf; *(BYTE***)((BYTE*)m + 0xaa8) = g_visForceBuf + k;
}
static void VisForceRestore(void* m) { if (!g_visForced) return; *(BYTE***)((BYTE*)m + 0xaa0) = g_visForceB; *(BYTE***)((BYTE*)m + 0xaa8) = g_visForceE; g_visForced = false; }
static bool VisForceOn() { static int on = -1; if (on < 0) on = GetFileAttributesW((GameDir() + L"DistrictPlanner.visforce").c_str()) != INVALID_FILE_ATTRIBUTES; return on != 0; }

static void VisRestore(void* m) {
    if (!g_visN) return;
    BYTE** v0 = *(BYTE***)((BYTE*)m + 0xaa0); memcpy(v0, g_visSave, g_visN * sizeof(BYTE*));
    *(BYTE***)((BYTE*)m + 0xaa8) = v0 + g_visN; g_visN = 0;
}
// a standing end of the manager within 0.7 m (horizontally) of p: its exact position (height too). The game attaches a new start to a standing end only
// where the heights agree too: starts asked at the ground height beside a node standing 0.4 m over it made a second node on the same spot (a dead end: user 2026-12-15)
static bool NodeNear(void* m, V3& p, float r) {
    BYTE* v[2] = {}; if (!ReadMem((BYTE*)m + 0x2b0, v, 16) || !v[0] || v[1] <= v[0]) return false;
    float best = r; V3 bp{}; bool found = false; int seen = 0;
    for (BYTE* it = v[1] - 8; it >= v[0] && seen < 600; it -= 8, ++seen) {
        BYTE* pc = nullptr; if (!ReadMem(it, &pc, 8) || !pc) continue; BYTE* nn[2] = {}; if (!ReadMem(pc + 0x20, nn, 16)) continue;
        for (BYTE* n : nn) { V3 q; if (!n || !ReadMem(n + 4, &q, 12)) continue; const float d = hypotf(q.x - p.x, q.z - p.z); if (d < best) { best = d; bp = q; found = true; } } }
    if (found) p = bp; return found;
}
static int LineRaw1(int mgrOffset, int type, int sub, int arg, const char* toolName, V3 a, V3 b) {
    BYTE* G = Game();
    void* m = *(void**)(G + F(mgrOffset));
    if (!m) return -100;
    V3 sp = *(V3*)(G + F(0xf6c));
    // the snap reads the current tool when it meets a building connection (a null tool faults at exe+0x3c7712)
    void* st = *(void**)(G + F(0xd428)); void* tool = nullptr;
    if (toolName && FindTool(toolName, &tool)) *(void**)(G + F(0xd428)) = tool;
    int r = -200; volatile int stage = 0; V3 a0{}, b0{};
    __try {
        a0 = a; b0 = b;
        if (g_blind) VisNearOnly(m, a, b, mgrOffset == 0xf908);
        else if (mgrOffset == 0xf908 && VisForceOn()) VisForce(m, a, b);
        if (mgrOffset == 0xf908 && !g_noSnapA && !g_probe) { V3 q = a; if (NodeNear(m, q, 0.7f)) { static int nn = 0; if (nn++ < 60) Log("start put on the standing end: %.2f %.2f %.2f -> y %.2f", a.x, a.z, a.y, q.y); a = q; } }
        g_noRoadSnap = g_noSnapA; *(V3*)(G + F(0xf6c)) = a; SnapNear(G, m, mgrOffset, type, sub); a = *(V3*)(G + F(0xf6c));
        // connections taken by this attempt (+0x28 of a building's connection record, 0x30 bytes each from +0xa10):
        // a cancelled or refused attempt left them marked as used, and later wires to that port were all refused
        BYTE* snapB[2] = { *(BYTE**)(G + F(0xf6a0)), nullptr }; void* save28[2][16] = {}; int nsave[2] = { 0, 0 };
        auto keep = [&](int k) {
            BYTE* bl = snapB[k]; if (!bl) return;
            BYTE* c0 = *(BYTE**)(bl + 0xa10); BYTE* c1 = *(BYTE**)(bl + 0xa18);
            for (BYTE* c = c0; c && c < c1 && nsave[k] < 16; c += gx::CS()) save28[k][nsave[k]++] = *(void**)(c + 0x28);
        };
        keep(0);
        void* sa[4] = { *(void**)(G + F(0xf648)), *(void**)(G + F(0xf650)), *(void**)(G + F(0xf6a0)), *(void**)(G + F(0xf690)) };
        V3 out{}; stage = 1;
        ((PStart_t)(At(R(0x4fbfd0))))(m, &a, (UINT64)(unsigned)sub, 0, arg, 0, &out);
        // start tangent: start (0x4fbfd0, 0x4fc350) copies the direction of the existing piece it attaches to into
        // mgr+0x328, and the update bends the new piece to continue it - that is what made arcs and loops. A zero
        // vector there (what start writes when nothing is attached) gives a straight piece.
        if ((g_straightLines || g_noSnapA) && !g_curveNow) *(V3*)((BYTE*)m + 0x328) = V3{ 0, 0, 0 };   // (an unsnapped start: a stale direction drew a ring)
        g_noRoadSnap = g_noSnapB; stage = 2; *(V3*)(G + F(0xf6c)) = b; SnapNear(G, m, mgrOffset, type, sub); b = *(V3*)(G + F(0xf6c)); g_noRoadSnap = false;
        snapB[1] = *(BYTE**)(G + F(0xf6a0)); if (snapB[1] == snapB[0]) snapB[1] = nullptr; keep(1);
        // a short piece out of an entrance: the end snaps back onto the same connection and the piece has no length
        // (the game refuses it). Then the end stays where the plan put it, on the footpath / street.
        if (fabsf(b.x - a.x) + fabsf(b.z - a.z) < 1.0f && fabsf(b0.x - a.x) + fabsf(b0.z - a.z) > 1.5f) {
            b = b0;
            *(void**)(G + F(0xf648)) = nullptr; *(void**)(G + F(0xf650)) = nullptr; *(void**)(G + F(0xf680)) = nullptr;
            *(void**)(G + F(0xf690)) = nullptr; *(void**)(G + F(0xf6a0)) = nullptr;
        }
        {   static int nr = 0; if (g_curveNow && nr++ < 20) Log("arc radius: mgr+0x48 %.2f +0x4c %.3f, wanted %.1f", *(float*)((BYTE*)m + 0x48), *(float*)((BYTE*)m + 0x4c), g_arcRNow); }
        // The game's arc piece is an arc of the wheel radius (mgr+0x48, 25 m by default, each wheel step x1.41) from the
        // start direction (+0x328), then straight on to b (in game 2026-12-04: pieces planned as one wide arc came out as a
        // 25 m bend and a straight - the user's "sharp corners"). The radius that makes the arc itself end in b:
        // R = |b - a|^2 / (2 |t x (b - a)|); an explicit job radius wins.
        // RE 2026-12-14 (update 0x5230e0, 0x52616e..): the direction a new piece continues is taken from the attached PIECE's curve (mgr+0x340)
        // at the attached NODE (mgr+0x428); start sets the node but not the piece, so the direction stayed what it was for the last piece anything
        // attached to (a tunnel's: -138 deg for every bend). The piece that owns the node goes in here
        if (mgrOffset == 0xf908) {
            BYTE* mm = (BYTE*)m; BYTE* node = *(BYTE**)(mm + 0x428);
            if (node && !*(void**)(mm + 0x340)) {
                BYTE* v[2] = {}; BYTE* found = nullptr;
                if (ReadMem(mm + 0x2b0, v, 16) && v[0] && v[1] > v[0]) for (BYTE* it = v[1] - 8; it >= v[0] && v[1] - it < 8 * 400; it -= 8) {
                    BYTE* pc = nullptr; if (!ReadMem(it, &pc, 8) || !pc) continue; BYTE* nn[2] = {}; if (!ReadMem(pc + 0x20, nn, 16)) continue;
                    if (nn[0] == node || nn[1] == node) { found = pc; break; } }
                if (found) *(void**)(mm + 0x340) = found; } }
        // an arc whose start found no tangent (the node before it was not taken as the start: the game's start wrote a zero vector)
        // came out as the game's own 35 / 50 m bend and a straight - the polygon with round corners the user saw on every bend (in
        // game 2026-12-14, shapecheck: built bends 3-14 m off the plan). The planned heading goes in
        if (g_curveNow && (g_sdxNow != 0 || g_sdzNow != 0)) { V3* tv = (V3*)((BYTE*)m + 0x328); const float gt = atan2f(tv->z, tv->x), pt = atan2f(g_sdzNow, g_sdxNow); float dd = fabsf(gt - pt); if (dd > 3.14159f) dd = 6.28318f - dd;
            const bool none = hypotf(tv->x, tv->z) < 1e-3f;
            static int ns = 0; if (ns++ < 500) Log("arc start: game tangent %s %.1f deg, planned %.1f deg, differ %.1f deg, from %.0f %.0f to %.0f %.0f", none ? "none" : "is", gt * 57.3f, pt * 57.3f, none ? -1.0f : dd * 57.3f, a.x, a.z, b.x, b.z);
            if (none) *tv = V3{ a.x - 2.0f * g_sdxNow, a.y, a.z - 2.0f * g_sdzNow }; }   // (+0x328 is a POINT behind the start, not a direction: the game's tangent is a - that point; a unit vector written there read as a point near the map's origin = the constant -138 deg tangent and a straight piece: 2026-12-15)
        if (g_curveNow) {
            float R = g_arcRNow < 0 ? 25.0f : g_arcRNow;   // -1: the game's own 25 m bend and straight (interchange ramps were laid out for it)
            // (R from the planned heading when there is one: +0x328 is a direction after one update and a POINT of the attached curve after another)
            if (R == 0) { V3 t = (g_sdxNow != 0 || g_sdzNow != 0) ? V3{ g_sdxNow, 0, g_sdzNow } : *(V3*)((BYTE*)m + 0x328); float tl = hypotf(t.x, t.z), cx = b.x - a.x, cz = b.z - a.z, cr = tl > 1e-3f ? fabsf(t.x * cz - t.z * cx) / tl : 0;
                R = cr > 1e-3f ? (cx * cx + cz * cz) / (2 * cr) : 0; }
            // (tighter than the game's own 25 m: left at 25 m and straight on - 15 of 92 cloverleaf pieces needing a
            // tighter exact arc were refused)
            if (g_arcRNow <= 0 && R > 0) R = std::max(R, 25.0f);
            if (R > 0) *(float*)((BYTE*)m + 0x48) = std::min(R, 20000.0f);
        }
        stage = 3; g_capTerr = type == 10; g_capLen = g_capN = 0; g_capBuf[0] = 0;
        ((PUpdate_t)(At(R(0x4fca80))))(m, &b, type, sub, 0, 0, 0, 0, 0, 0);
        g_capTerr = false;
        if (mgrOffset == 0xf908 && g_curveNow) { static int na = 0; if (na++ < 400) { const V3 t3 = *(V3*)((BYTE*)m + 0x328);
            Log("RE after update: start %.0f %.0f end %.0f %.0f planned %.1f deg, +328 (%.2f %.2f %.2f) +340 %p R %.1f", a.x, a.z, b.x, b.z, atan2f(g_sdzNow, g_sdxNow) * 57.3f, t3.x, t3.y, t3.z, *(void**)((BYTE*)m + 0x340), *(float*)((BYTE*)m + 0x48)); } }
        if (type == 10 && *(const int*)((const BYTE*)m + 0x31c) == 1118) { static int nh = 0;
            if (nh++ < 60) Log("bridge hill: a %.1f %.1f %.1f b %.1f %.1f %.1f, %d points under the ground:%s", a.x, a.y, a.z, b.x, b.y, b.z, g_capN, g_capBuf); }
        VisRestore(m); VisForceRestore(m);      // before the commit: it adds and removes pieces itself
        if (type == 10 || type == 20 || !((const BYTE*)m)[0x315]) {   // bridges, tunnels, and any refused preview: the game's reason (mgr+0x31c, a message id of soviet*.btf: 1108 other
            // infrastructure, 1118 a hill - the ground above a bridge end by more than mgr+0x24)
            const BYTE* q = (const BYTE*)m; static int nb = 0;
            if (nb++ < 600) Log("preview %s type %d: valid %d, reason %d, mgr20 %.2f mgr24 %.2f, a %.1f %.1f %.1f b %.1f %.1f %.1f", g_probe ? "probe" : "build", type,
                (int)q[0x315], *(const int*)(q + 0x31c), *(const float*)(q + 0x20), *(const float*)(q + 0x24), a.x, a.y, a.z, b.x, b.y, b.z);
        }
        void* p428 = *(void**)((BYTE*)m + 0x428); void* p430 = *(void**)((BYTE*)m + 0x430);
        {   static int nl2 = 0, nl2p = 0;
            if ((mgrOffset == 0xf7a0 && nl2++ < 400) || (mgrOffset == 0xf968 && nl2p++ < 30))
                Log("SNAP mgr+0x%x a(%.1f %.1f)->(%.1f %.1f) objs %p %p %p %p | b(%.1f %.1f)->(%.1f %.1f) objs %p %p %p %p", mgrOffset, a0.x, a0.z, a.x, a.z, sa[0], sa[1], sa[2], sa[3],
                    b0.x, b0.z, b.x, b.z, *(void**)(G + F(0xf648)), *(void**)(G + F(0xf650)), *(void**)(G + F(0xf6a0)), *(void**)(G + F(0xf690))); }
        if (mgrOffset != 0xf7a0 && mgrOffset != 0xf968) {
            static int nlog = 0;
            if (nlog++ < 40) Log("LINE mgr+0x%x type %d sub %d arg %d: a %.1f %.1f %.1f -> %.1f %.1f %.1f, b %.1f %.1f %.1f -> %.1f %.1f %.1f, preview %p %p, snap objs %p %p %p %p",
                mgrOffset, type, sub, arg, a0.x, a0.y, a0.z, a.x, a.y, a.z, b0.x, b0.y, b0.z, b.x, b.y, b.z, p428, p430,
                *(void**)(G + F(0xf648)), *(void**)(G + F(0xf650)), *(void**)(G + F(0xf6a0)), *(void**)(G + F(0xf690)));
        }
        stage = 4;
        if (g_probe && g_probeLog > 0) { --g_probeLog;
            Log("PROBE a(%.1f %.1f)->(%.1f %.1f %.1f) bld %p | b(%.1f %.1f)->(%.1f %.1f) bld %p | valid %d preview %p %p", a0.x, a0.z, a.x, a.y, a.z, snapB[0], b0.x, b0.z, b.x, b.z, *(void**)(G + F(0xf6a0)), (int)((BYTE*)m)[0x315], p428, p430); }
        if (g_probe) {
            // probe only: mgr+0x315 is the preview's validity (1 = the game would take the piece; found by comparing the
            // manager after 400 previews with their commit results - no exception on roads, footpaths and wires)
            r = ((BYTE*)m)[0x315] ? 1 : 0;
            ((PCancel_t)(At(R(0x520530))))(m);
        }
        else if (p430 && p428 != p430) {
            // the real test: the manager's node list (mgr+0x298..0x2a0) grows when the game accepts the piece
            size_t n0 = (size_t)(*(BYTE**)((BYTE*)m + 0x2a0) - *(BYTE**)((BYTE*)m + 0x298)) / 8;
            // Proof that the game accepted the piece: one of the network's own lists grows (new node pair at
            // +0x298/+0x2b0 for a free-standing piece, +0x260/+0x278/+0x2d0 when it joins existing ends). A refused
            // piece only clears the preview (+0x410, +0x638) - the node count alone missed joined pieces.
            size_t c0 = NetSize(m);
            void* rm = *(void**)(G + F(0xf7a0));
            size_t rr0 = mgrOffset == 0xf968 && rm ? NetSize(rm) : 0;
            ((PCommit_t)(At(R(0x518a10))))(m, 0, 0, 0, 0, 0, 0);
            size_t c1 = NetSize(m);
            if (mgrOffset == 0xf968 && rm) { size_t rr1 = NetSize(rm); if (rr1 != rr0) Log("FOOTPATH JOINED THE ROAD: road lists %zu -> %zu", rr0, rr1); }
            r = c1 > c0 ? 1 : 0;

            static int nl3 = 0, nl3p = 0;
            if ((mgrOffset == 0xf968 ? nl3p++ : nl3++) < 400) Log("COMMIT mgr+0x%x lists %zu -> %zu (%s) %.1f %.1f -> %.1f %.1f", mgrOffset, c0, c1, r == 1 ? "built" : "REFUSED", a.x, a.z, b.x, b.z);
        }
        else { static int nc = 0, ncp = 0; if ((mgrOffset == 0xf968 ? ncp++ : nc++) < 30) Log("NO PREVIEW mgr+0x%x p428 %p p430 %p a %.1f %.1f b %.1f %.1f", mgrOffset, p428, p430, a.x, a.z, b.x, b.z); ((PCancel_t)(At(R(0x520530))))(m); r = 0; }
        if (r != 1 || g_probe)          // nothing was built (refused or only a probe): give the connections back
            for (int k = 0; k < 2; ++k) if (snapB[k]) {
                BYTE* c0 = *(BYTE**)(snapB[k] + 0xa10); BYTE* c1 = *(BYTE**)(snapB[k] + 0xa18); int i2 = 0;
                for (BYTE* c = c0; c && c < c1 && i2 < nsave[k]; c += gx::CS(), ++i2) *(void**)(c + 0x28) = save28[k][i2];
            }
    } __except (CrashInfo(GetExceptionInformation(), "line", stage)) { r = -300; VisRestore(m); VisForceRestore(m); }
    *(V3*)(G + F(0xf6c)) = sp; *(void**)(G + F(0xd428)) = st;
    return r;
}
static int LineSeen(int mgrOffset, int type, int sub, int arg, const char* toolName, V3 a, V3 b) {
    int r = LineRaw1(mgrOffset, type, sub, arg, toolName, a, b);
    if (r == 0 && (mgrOffset == 0xf7a0 || mgrOffset == 0xf908)) { g_blind = true; r = LineRaw1(mgrOffset, type, sub, arg, toolName, a, b); g_blind = false; }
    return r;
}

// A refused piece is tried again as two halves (a long piece over uneven ground or across another line is refused
// whole). Retrying without the end snaps was tried and dropped: an unattached driveway end comes out as a loop.
// capacity of a line type in MW, as the game's tool tip shows it (exe+0x3bce90: edx type 10 overhead / 20 cable,
// r8d variant 0..3 = eletric_low0..3, r9d 9, [rsp+20] 1, [rsp+28] 0; constants only)
typedef float (*LineCap_t)(void*, int, int, int, unsigned char, unsigned char, unsigned char);
static float LineCapacity(int type, int sub) {
    __try { return ((LineCap_t)(At(R(0x3bce90))))(Game(), type, sub, 9, 1, 0, 0); } __except (1) { return -1; }
}
static int g_probeCount = 0;    // probes asked of the game (each keeps a preview in memory)
// Each probe leaves the game's preview of the piece in memory (in-game 2026-11-30: one big build made ~115 000 wire
// probes - up to 10 000 for one wire - and ~2.7 GB more, the PC froze swapping). A whole build gets a budget; past it
// a probe answers "refused" without asking the game.
static int g_probeBudget = 1 << 30; static DWORD g_probeBudgetAt = 0;   // lifted 15 min after the build started
static bool LineProbe(int mgrOffset, int type, int sub, int arg, const char* toolName, V3 a, V3 b) {
    if (g_probeBudgetAt && GetTickCount() - g_probeBudgetAt > 15 * 60 * 1000) { g_probeBudget = 1 << 30; g_probeBudgetAt = 0; }
    if (g_probeBudget <= 0) { static DWORD lastLog = 0; if (GetTickCount() - lastLog > 5000) { lastLog = GetTickCount(); Log("probe budget of the build used up: further probes refused (memory)"); } return false; }
    --g_probeBudget; ++g_probeCount;
    g_probe = true; int r = LineSeen(mgrOffset, type, sub, arg, toolName, a, b); g_probe = false;
    return r == 1;
}
// Remove a stretch of footpath from a to b (both on the footpath) the way the game's "pedestrianway_cancel" tool does
// it (seen with the path-call logging, 2026-11-28): start with r8 = 1 and argument -20, update to the far point with
// type 100, commit. With the user's construction settings the stretch went at once. 1 = the network changed.
// The game's area demolition (tool terrain_demolish, recorded from a mouse drag 2026-12-01): every frame it hovers the
// line manager (update type 101), presses (start r8 1, -20) and commits - whatever line lies under the cursor goes.
static void LogBrushStats(const int* mg, const int* mark, const int* up) {
    std::string t; char b[40]; for (int k = 0; k < 13; ++k) { snprintf(b, sizeof(b), " %x:%d/%d", mg[k], mark[k], up[k]); t += b; }
    Log("demolish brush marked/updated per manager:%s", t.c_str());
}
// RE: DistrictPlanner.brushtool "name" - another game tool instead of terrain_demolish (own function: std::wstring cannot live in a __try function)
static const char* BrushToolName() {
    static char tn[64] = ""; static DWORD tnT = 0;
    if (GetTickCount() - tnT > 500) { tnT = GetTickCount(); tn[0] = 0; if (FILE* f = _wfopen((GameDir() + L"DistrictPlanner.brushtool").c_str(), L"r")) { fscanf(f, "%63s", tn); fclose(f); } }
    return tn[0] ? tn : "terrain_demolish";
}
static int DemolishBrush(int mgrOffset, V3 a) {
    // Recorded 2026-12-06 from a real stroke (path logging): with terrain_demolish selected the game calls update(type 101)
    // on EVERY network manager each frame at the cursor and commit (r8 0, no start!) on those that have a marked preview.
    // The old start+commit on one manager marked pieces that never went.
    BYTE* G = Game();
    static const int kMgrs[] = { 0xf7a0, 0xf7a8, 0xf908, 0xf9c0, 0xf968, 0xf800, 0xf858, 0xf8b0, 0xfa98, 0xfa20, 0xfa18, 0xfa40, 0xfa30 };
    V3 sp = *(V3*)(G + F(0xf6c)); void* st = *(void**)(G + F(0xd428)); void* tool = nullptr;
    if (!FindTool(BrushToolName(), &tool)) return -101;
    *(void**)(G + F(0xd428)) = tool;
    int r = 0;
    a.y = eng::TerrainHeight(a.x, a.z);
    for (int mo : kMgrs) {
        if (mgrOffset && mgrOffset != mo) continue;
        void* m = *(void**)(G + F(mo)); if (!m) continue;
        __try {
            *(V3*)(G + F(0xf6c)) = a;
            SnapNear(G, m, mo, 101, 0); V3 q = *(V3*)(G + F(0xf6c));     // the piece under the "cursor", as the game's pick
            ((PUpdate_t)(At(R(0x4fca80))))(m, &q, 101, 0, 0, 0, 0, 0, 0, 0);
            void* p428 = *(void**)((BYTE*)m + 0x428); void* p430 = *(void**)((BYTE*)m + 0x430);
            if (mgrOffset && !(p430 && p428 != p430)) Log("demolish brush probe mgr 0x%x: asked %.1f %.1f, snapped %.1f %.1f, preview %p %p, flag315 %d", mo, a.x, a.z, q.x, q.z, p428, p430, (int)*((BYTE*)m + 0x315));
            static int nUp[16], nMark[16], nCall = 0; int ix = 0; while (ix < 13 && kMgrs[ix] != mo) ++ix; ++nUp[ix];
            if (p430 && p428 != p430) { ((PCommit_t)(At(R(0x518a10))))(m, 0, 0, 0, 0, 0, 0); ++r; ++nMark[ix]; }
            if (++nCall % 1000 == 0) LogBrushStats(kMgrs, nMark, nUp);
        } __except (CrashInfo(GetExceptionInformation(), "demolish brush", 0)) { r = -300; break; }
    }
    *(V3*)(G + F(0xf6c)) = sp; *(void**)(G + F(0xd428)) = st;
    return r > 0 ? 1 : r;
}
// test: DistrictPlanner.traceupd "name mgrOffset x z" - one update(type 101) of the brush at that point with an instruction trace (trap flag) of the game's code
static std::vector<unsigned>* g_tuRva = nullptr; static volatile LONG g_tuOn = 0, g_tuGrace = 0; static DWORD g_tuTid = 0;
static LONG CALLBACK TraceUpdVeh(EXCEPTION_POINTERS* ep) {
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP || GetCurrentThreadId() != g_tuTid) return EXCEPTION_CONTINUE_SEARCH;
    if (!g_tuOn) { if (g_tuGrace > 0) { --g_tuGrace; ep->ContextRecord->EFlags &= ~0x100u; return EXCEPTION_CONTINUE_EXECUTION; } return EXCEPTION_CONTINUE_SEARCH; }
    if (g_tuRva && g_tuRva->size() < 800000) { g_tuRva->push_back((unsigned)(ep->ContextRecord->Rip - (UINT64)GetModuleHandleW(nullptr))); ep->ContextRecord->EFlags |= 0x100; }
    else ep->ContextRecord->EFlags &= ~0x100u;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static void TracedUpdateCall(void* m, V3* q) {
    static bool veh = false; if (!veh) { veh = true; AddVectoredExceptionHandler(1, TraceUpdVeh); }
    if (!g_tuRva) g_tuRva = new std::vector<unsigned>(); g_tuRva->clear(); g_tuRva->reserve(800000);
    g_tuTid = GetCurrentThreadId(); g_tuOn = 1; __writeeflags(__readeflags() | 0x100);
    ((PUpdate_t)(At(R(0x4fca80))))(m, q, 101, 0, 0, 0, 0, 0, 0, 0);
    g_tuGrace = 3; __writeeflags(__readeflags() & ~0x100u); g_tuOn = 0;
}
static void TracedCommitCall(void* m) {
    static bool veh = false; if (!veh) { veh = true; AddVectoredExceptionHandler(1, TraceUpdVeh); }
    if (!g_tuRva) g_tuRva = new std::vector<unsigned>(); g_tuRva->clear(); g_tuRva->reserve(800000);
    g_tuTid = GetCurrentThreadId(); g_tuOn = 1; __writeeflags(__readeflags() | 0x100);
    ((PCommit_t)(At(R(0x518a10))))(m, 0, 0, 0, 0, 0, 0);
    g_tuGrace = 3; __writeeflags(__readeflags() & ~0x100u); g_tuOn = 0;
}
static void TraceUpdDump(const char* nm) {
    std::set<unsigned> u(g_tuRva->begin(), g_tuRva->end()); char fnm[96]; snprintf(fnm, sizeof(fnm), "DistrictPlanner.trace.%s.txt", nm);
    std::wstring fn = GameDir() + std::wstring(fnm, fnm + strlen(fnm)); FILE* f = _wfopen(fn.c_str(), L"w");
    if (f) { fprintf(f, "steps %zu distinct %zu%c", g_tuRva->size(), u.size(), 10); for (unsigned r : u) fprintf(f, "%x%c", r, 10); fclose(f); }
    { char on[96]; snprintf(on, sizeof(on), "DistrictPlanner.trace.%s.ord", nm); std::wstring fo = GameDir() + std::wstring(on, on + strlen(on)); FILE* g = _wfopen(fo.c_str(), L"wb");
      if (g) { size_t n = std::min<size_t>(g_tuRva->size(), 60000); fwrite(g_tuRva->data(), 4, n, g); fclose(g); } }
    Log("traceupd %s: %zu steps, %zu distinct", nm, g_tuRva->size(), u.size());
}
static void TraceUpdTest(const char* nm, int mo, V3 a) {
    BYTE* G = Game(); V3 sp = *(V3*)(G + F(0xf6c)); void* st = *(void**)(G + F(0xd428)); void* tool = nullptr;
    if (!FindTool(BrushToolName(), &tool)) return; *(void**)(G + F(0xd428)) = tool;
    void* m = *(void**)(G + F(mo)); if (!m) return; a.y = eng::TerrainHeight(a.x, a.z);
    __try { *(V3*)(G + F(0xf6c)) = a; SnapNear(G, m, mo, 101, 0); V3 q = *(V3*)(G + F(0xf6c)); Log("traceupd: asked %.1f %.1f snapped %.1f %.1f", a.x, a.z, q.x, q.z);
        TracedUpdateCall(m, &q);
        void* p428 = *(void**)((BYTE*)m + 0x428); void* p430 = *(void**)((BYTE*)m + 0x430); Log("traceupd: preview %p %p, +0x528 %x", p428, p430, *(unsigned*)((BYTE*)m + 0x528));
        { BYTE* mm = (BYTE*)m; BYTE** c0 = *(BYTE***)(mm + 0xaa0); BYTE** c1 = *(BYTE***)(mm + 0xaa8); int nc = c0 && c1 >= c0 ? (int)(c1 - c0) : -1;
          Log("traceupd: mode +0x258 %d +0x25c %d | +0x340 %p +0x390 %d +0x380 %p | candidates %d", *(int*)(mm + 0x258), (int)*(BYTE*)(mm + 0x25c), *(void**)(mm + 0x340), (int)*(BYTE*)(mm + 0x390), *(void**)(mm + 0x380), nc);
          for (int i = 0; i < nc && i < 4; ++i) { BYTE* cp = (BYTE*)c0[i]; if (cp) Log("traceupd: cand %d %p type +0x120 %d +0x138 %p +0xc8 %p +0x12c %d", i, cp, *(int*)(cp + 0x120), *(void**)(cp + 0x138), *(void**)(cp + 0xc8), *(int*)(cp + 0x12c)); } }
        if (p430 && p428 != p430) { ((PCommit_t)(At(R(0x518a10))))(m, 0, 0, 0, 0, 0, 0); Log("traceupd: after commit +0x370 %p +0x528 %x +0x380 %p", *(void**)((BYTE*)m + 0x370), *(unsigned*)((BYTE*)m + 0x528), *(void**)((BYTE*)m + 0x380)); }
    } __except (CrashInfo(GetExceptionInformation(), "traceupd", 0)) { g_tuOn = 0; }
    *(V3*)(G + F(0xf6c)) = sp; *(void**)(G + F(0xd428)) = st; TraceUpdDump(nm);
}
static int LineRemove(int mgrOffset, V3 a, V3 b, const char* toolName = "pedestrianway_cancel") {
    BYTE* G = Game();
    void* m = *(void**)(G + F(mgrOffset));
    if (!m) return -100;
    V3 sp = *(V3*)(G + F(0xf6c)); void* st = *(void**)(G + F(0xd428)); void* tool = nullptr;
    if (FindTool(toolName, &tool)) *(void**)(G + F(0xd428)) = tool;
    int r = -200;
    __try {
        a.y = eng::TerrainHeight(a.x, a.z); b.y = eng::TerrainHeight(b.x, b.z);
        *(V3*)(G + F(0xf6c)) = a; V3 out{};
        ((PUpdate_t)(At(R(0x4fca80))))(m, &a, 101, 0, 0, 0, 0, 0, 0, 0);   // hover: the game does this before the press
        ((PStart_t)(At(R(0x4fbfd0))))(m, &a, 1, 0, -20, 0, &out);
        *(V3*)(G + F(0xf6c)) = b;
        ((PUpdate_t)(At(R(0x4fca80))))(m, &b, 100, 0, 0, 0, 0, 0, 0, 0);
        void* p428 = *(void**)((BYTE*)m + 0x428); void* p430 = *(void**)((BYTE*)m + 0x430);
        { static int nd = 0; if (nd < 8 && p428 && p430) { ++nd; BYTE* o[2] = { (BYTE*)p428, (BYTE*)p430 };
            for (int k = 0; k < 2; ++k) { unsigned w[40] = {}; ReadMem(o[k], w, sizeof(w)); char ln[400]; int n = 0;
                for (int i = 0; i < 40; ++i) n += snprintf(ln + n, sizeof(ln) - n, "%x ", w[i]);
                Log("LRDUMP %s preview%d: %s", toolName, k, ln); }
            unsigned s[8] = {}; ReadMem((BYTE*)m + 0x370, s, 16); unsigned t[4] = {}; ReadMem((BYTE*)m + 0x528, t, 8); Log("LRDUMP mgr+0x370 %x %x %x %x | +0x528 %x %x", s[0], s[1], s[2], s[3], t[0], t[1]); } }
        if (p430 && p428 != p430) {
            ((PCommit_t)(At(R(0x518a10))))(m, 0, 0, 0, 0, 0, 0);
            r = 1;                                            // committed: the stretch is marked and goes a little later
        } else { ((PCancel_t)(At(R(0x520530))))(m); r = 0; }
    } __except (CrashInfo(GetExceptionInformation(), "line remove", 0)) { r = -300; }
    *(V3*)(G + F(0xf6c)) = sp; *(void**)(G + F(0xd428)) = st;
    { static int nlg = 0; if (nlg++ < 80) Log("%s stretch %.1f %.1f -> %.1f %.1f marked for removal: %s", toolName, a.x, a.z, b.x, b.z, r == 1 ? "yes" : "NO (no preview)"); }
    return r;
}
static int LineRaw(int mgrOffset, int type, int sub, int arg, const char* toolName, V3 a, V3 b) {
    int r = LineSeen(mgrOffset, type, sub, arg, toolName, a, b);
    if (r != 0) return r;
    // the game refuses pieces shorter than about 9 m (roads) / 5 m (footpaths): a short link that meets a line at a
    // right angle is drawn to a point further along that line instead (a slanted join of the minimum length)
    float len = hypotf(b.x - a.x, b.z - a.z), need = mgrOffset == 0xf7a0 ? 10.0f : 5.5f;
    if (len > 0.5f && len < need && (mgrOffset == 0xf7a0 || mgrOffset == 0xf968)) {
        float px = -(b.z - a.z) / len, pz = (b.x - a.x) / len, k = sqrtf(need * need - len * len);
        for (int sgn = 1; sgn >= -1; sgn -= 2) {
            V3 c{ b.x + px * k * sgn, b.y, b.z + pz * k * sgn };
            r = LineSeen(mgrOffset, type, sub, arg, toolName, a, c);
            Log("retry slanted (%.1f m -> %.1f m): %d", len, need, r);
            if (r == 1) return r;
        }
        return 0;
    }
    if (mgrOffset == 0xf968) {
        // a footpath ending on a road's axis (entrance link, v0.96): the game takes the join only at some points of the
        // road (in-game: a link aimed at x -189.6 was committed ending at -190.5, two others aimed there were refused).
        // The end is moved along the road 1-5 m either way until the game takes it; never built in halves (that
        // left a dead-end stub at the house).
        std::vector<std::vector<V3>> roads; ListNetLines(0xf7a0, roads);
        float dx = 0, dz = 0; bool onRoad = false;
        for (auto& L : roads) for (size_t k = 0; k + 1 < L.size() && !onRoad; ++k) {
            float ux = L[k + 1].x - L[k].x, uz = L[k + 1].z - L[k].z, l2 = ux * ux + uz * uz;
            if (l2 < 0.01f) continue;
            float t = ((b.x - L[k].x) * ux + (b.z - L[k].z) * uz) / l2;
            if (t < 0 || t > 1) continue;
            if (hypotf(L[k].x + ux * t - b.x, L[k].z + uz * t - b.z) < 0.6f) { float l = sqrtf(l2); dx = ux / l; dz = uz / l; onRoad = true; }
        }
        if (onRoad) {
            for (float s : { 1.0f, -1.0f, 2.0f, -2.0f, 3.0f, -3.0f, 4.0f, -4.0f, 5.0f, -5.0f }) {
                V3 c{ b.x + dx * s, b.y, b.z + dz * s }; c.y = TerrainHeight(c.x, c.z) + (b.y - TerrainHeight(b.x, b.z));
                r = LineSeen(mgrOffset, type, sub, arg, toolName, a, c);
                if (r == 1) { Log("footpath onto the road: taken with the end moved %.0f m along it", s); return r; }
            }
            Log("footpath onto the road at %.1f %.1f: refused at every point within 5 m", b.x, b.z);
            return 0;
        }
    }
    V3 m{ (a.x + b.x) / 2, (a.y + b.y) / 2, (a.z + b.z) / 2 };
    if (g_noHalves) return 0;     // route pieces: a lone half was left bent (a hump) with the other half refused (replay 2026-12-01)
    int r1 = LineSeen(mgrOffset, type, sub, arg, toolName, a, m);
    int r2 = LineSeen(mgrOffset, type, sub, arg, toolName, m, b);
    Log("retry in halves: %d %d", r1, r2);
    return (r1 == 1 && r2 == 1) ? 1 : 0;
}

// Logging detours on the path tool functions, to learn their arguments from the game's own use.
typedef void* (*P10)(void*, void*, UINT64, UINT64, UINT64, UINT64, UINT64, UINT64, UINT64, UINT64);
static P10 t_PathUpdate, t_PathStart, t_PathCommit;
static int MgrOffset(void* m) {
    BYTE* G = Game();
    for (int o = 0xf000; o < 0xfc00; o += 8) if (*(void**)(G + o) == m) return o;
    return 0;
}
static const char* CurToolName() {          // the game's current tool record (G+0xd428): its name is at +0
    static char nm[64]; nm[0] = 0;
    __try { BYTE* t = *(BYTE**)(Game() + F(0xd428)); if (t) { strncpy(nm, (const char*)t, 63); nm[63] = 0; } } __except (EXCEPTION_EXECUTE_HANDLER) { strcpy(nm, "?"); }
    return nm;
}
static void DumpMgr(const char* tag, void* m) {     // bridge study: the manager's state words, to compare a road and a bridge
    static int n = 0; if (n++ >= 40) return;
    __try {
        char o[1400]; int k = 0;
        for (int off = 0x2f0; off < 0x480 && k < 1380; off += 4) k += snprintf(o + k, sizeof(o) - k, (off & 0x3f) == 0x30 ? " | %08x" : " %08x", *(DWORD*)((BYTE*)m + off));
        Log("MGR %s tool '%s' +0x2f0:%s", tag, CurToolName(), o);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
static void* d_PathUpdate(void* m, void* p, UINT64 a3, UINT64 a4, UINT64 a5, UINT64 a6, UINT64 a7, UINT64 a8, UINT64 a9, UINT64 a10) {
    static void* lm; static UINT64 l[8]; static int n = 0;
    UINT64 c[8] = { a3 & 0xffffffff, a4 & 0xffffffff, a5 & 0xff, a6 & 0xff, a7 & 0xff, a8, a9 & 0xff, a10 & 0xff };
    if (n < 400 && (m != lm || memcmp(c, l, sizeof(c)) != 0)) {
        ++n; lm = m; memcpy(l, c, sizeof(c));
        const float* f = (const float*)p;
        Log("PATH update mgr %p (game+0x%x) pos %.1f %.1f %.1f type %d sub %d a5 %d a6 %d a7 %d a8 %p a9 %d a10 %d thread %lu",
            m, MgrOffset(m), f ? f[0] : 0, f ? f[1] : 0, f ? f[2] : 0, (int)c[0], (int)c[1], (int)c[2], (int)c[3], (int)c[4], (void*)a8, (int)c[6], (int)c[7], GetCurrentThreadId());
    }
    return t_PathUpdate(m, p, a3, a4, a5, a6, a7, a8, a9, a10);
}
static void* d_PathStart(void* m, void* p, UINT64 a3, UINT64 a4, UINT64 a5, UINT64 a6, UINT64 a7, UINT64 a8, UINT64 a9, UINT64 a10) {
    static int n = 0;
    if (n < 400) { ++n; const float* f = (const float*)p;
        Log("PATH start mgr %p (game+0x%x) tool '%s' pos %.1f %.1f %.1f r8 %llx r9 %d a5 %d a6 %llx a7 %p", m, MgrOffset(m), CurToolName(), f ? f[0] : 0, f ? f[1] : 0, f ? f[2] : 0, a3, (int)(a4 & 0xff), (int)a5, a6, (void*)a7); }
    return t_PathStart(m, p, a3, a4, a5, a6, a7, a8, a9, a10);
}
static void* d_PathCommit(void* m, void* p, UINT64 a3, UINT64 a4, UINT64 a5, UINT64 a6, UINT64 a7, UINT64 a8, UINT64 a9, UINT64 a10) {
    static int n = 0;
    DumpMgr("commit", m);
    if (n < 400) { ++n; Log("PATH commit mgr %p (game+0x%x) rdx %p r8 %llx r9 %llx a5 %d a6 %d a7 %d | preview %p %p", m, MgrOffset(m), p, a3, a4, (int)(a5 & 0xff), (int)(a6 & 0xff), (int)(a7 & 0xff),
                       *(void**)((BYTE*)m + 0x428), *(void**)((BYTE*)m + 0x430)); }
    return t_PathCommit(m, p, a3, a4, a5, a6, a7, a8, a9, a10);
}
static void* Detour(DWORD rva, int stolen, void* hook) {
    BYTE* fn = At(rva);
    BYTE* tr = (BYTE*)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tr) return nullptr;
    memcpy(tr, fn, stolen);
    BYTE jmp[14] = { 0xff, 0x25, 0, 0, 0, 0 };
    UINT64 back = (UINT64)(fn + stolen); memcpy(jmp + 6, &back, 8); memcpy(tr + stolen, jmp, 14);
    DWORD old;
    if (!VirtualProtect(fn, 32, PAGE_EXECUTE_READWRITE, &old)) return nullptr;
    UINT64 to = (UINT64)hook; memcpy(jmp + 6, &to, 8); memcpy(fn, jmp, 14);
    for (int i = 14; i < stolen; ++i) fn[i] = 0x90;
    VirtualProtect(fn, 32, old, &old);
    FlushInstructionCache(GetCurrentProcess(), fn, 32);
    return tr;
}
// logs who removes buildings from the game's list (exe 0x17b600(G, building, flag), 15 bytes stolen): the call chain as RVAs
typedef void (*RemoveFn_t)(BYTE*, BYTE*, bool);
static RemoveFn_t t_RemoveBld = nullptr;
static void d_RemoveBld(BYTE* G, BYTE* bl, bool f) {
    static int n = 0;
    if (n < 60) { ++n; void* st[24]; USHORT c = RtlCaptureStackBackTrace(0, 24, st, nullptr); char buf[400]; int w = 0; BYTE* b0 = Base();
        for (USHORT i = 1; i < c && w < 360; ++i) w += snprintf(buf + w, sizeof(buf) - w, " %llx", (unsigned long long)((BYTE*)st[i] - b0));
        const char* nm = nullptr; __try { nm = *(const char**)(bl + 0x318); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        Log("REMOVE building %p '%s' flag %d chain:%s", bl, nm ? nm : "?", (int)f, buf); }
    t_RemoveBld(G, bl, f);
}
// logs the call chain of the person functions while armed (flag file DistrictPlanner.chainarm): who kills / moves a person
static volatile LONG g_chainArm = 0; static volatile LONG g_chainN = 0;
static void LogChain(const char* fn, UINT64 a, UINT64 b, UINT64 c, UINT64 d = 0) {
    if (!g_chainArm || InterlockedIncrement(&g_chainN) > 6000) return;
    void* st[16]; USHORT cnt = RtlCaptureStackBackTrace(0, 16, st, nullptr); char buf[300]; int w = 0; BYTE* b0 = Base();
    for (USHORT i = 2; i < cnt && w < 260; ++i) w += snprintf(buf + w, sizeof(buf) - w, " %llx", (unsigned long long)((BYTE*)st[i] - b0));
    Log("CHAIN %s a %llx b %llx c %llx d %llx chain:%s", fn, a, b, c, d, buf);
}
#define CHAIN_HOOK(NAME, RVA, STOL)     static UINT64 (*t_##NAME)(UINT64, UINT64, UINT64, UINT64, UINT64) = nullptr;     static UINT64 d_##NAME(UINT64 a, UINT64 b, UINT64 c, UINT64 d, UINT64 e) { LogChain(#NAME, a, b, c, d); return t_##NAME(a, b, c, d, e); }
CHAIN_HOOK(fnP56abb0, 0x56abb0, 14)
CHAIN_HOOK(fnP569980, 0x569980, 14)
CHAIN_HOOK(fnP563320, 0x563320, 14)
CHAIN_HOOK(fnP519f60, 0x519f60, 19)
// RE helper: instruction trace (trap flag) of one call of the line manager's per-frame state machine (exe 0x546bb0) while a path is pending
// (manager+0x380 != 0): DistrictPlanner.tracearm "name mgrGameOffset" -> DistrictPlanner.trace.<name>.txt, every distinct RVA executed
static volatile LONG g_trActive = 0, g_trArm = 0; static BYTE* g_trMgr = nullptr; static char g_trName[32] = {};
static std::vector<unsigned>* g_trRva = nullptr; static const size_t kTrMax = 600000; static DWORD g_trTid = 0;
static void (*t_Tool546)(BYTE*) = nullptr;
static LONG CALLBACK TraceVeh(EXCEPTION_POINTERS* ep) {
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP || !g_trActive || GetCurrentThreadId() != g_trTid) return EXCEPTION_CONTINUE_SEARCH;
    BYTE* b0 = (BYTE*)GetModuleHandleW(nullptr); UINT64 rip = ep->ContextRecord->Rip;
    if (g_trRva && g_trRva->size() < kTrMax) { g_trRva->push_back((unsigned)(rip - (UINT64)b0)); ep->ContextRecord->EFlags |= 0x100; }
    else ep->ContextRecord->EFlags &= ~0x100u;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static void TraceDump() {
    std::set<unsigned> u(g_trRva->begin(), g_trRva->end());
    char nm[96]; snprintf(nm, sizeof(nm), "DistrictPlanner.trace.%s.txt", g_trName);
    std::wstring fn = GameDir() + std::wstring(nm, nm + strlen(nm)); FILE* f = _wfopen(fn.c_str(), L"w");
    if (f) { fprintf(f, "steps %zu distinct %zu\n", g_trRva->size(), u.size()); for (unsigned r : u) fprintf(f, "%x\n", r); fclose(f); }
    Log("trace %s: %zu steps, %zu distinct addresses", g_trName, g_trRva->size(), u.size());
}
static std::set<unsigned>* g_trAll = nullptr; static DWORD g_trUntil = 0; static int g_trCalls = 0;
static void d_Tool546(BYTE* mgr) {
    if (g_trArm && (!g_trMgr || mgr == g_trMgr) && GetTickCount() < g_trUntil) {
        g_trTid = GetCurrentThreadId(); if (!g_trRva) g_trRva = new std::vector<unsigned>(); g_trRva->clear(); if (g_trRva->capacity() < kTrMax) g_trRva->reserve(kTrMax);
        if (!g_trAll) g_trAll = new std::set<unsigned>();
        g_trActive = 1; __writeeflags(__readeflags() | 0x100); t_Tool546(mgr); __writeeflags(__readeflags() & ~0x100u); g_trActive = 0;
        ++g_trCalls; g_trAll->insert(g_trRva->begin(), g_trRva->end());
    } else {
        if (g_trArm && (!g_trMgr || mgr == g_trMgr) && GetTickCount() >= g_trUntil) {      // time is up: write what was seen
            g_trArm = 0; if (g_trAll) { g_trRva->clear(); g_trRva->assign(g_trAll->begin(), g_trAll->end()); Log("trace %s: %d calls traced", g_trName, g_trCalls); TraceDump(); g_trAll->clear(); } }
        t_Tool546(mgr);
    }
}
static void TraceTick() {
    std::wstring fn = GameDir() + L"DistrictPlanner.tracearm"; FILE* f = _wfopen(fn.c_str(), L"r"); if (!f) return;
    char nm[32] = "x"; int off = 0xfa08; fscanf(f, "%31s %x", nm, &off); fclose(f); DeleteFileW(fn.c_str());
    static bool inst = false; if (!inst) { inst = true; AddVectoredExceptionHandler(1, TraceVeh); t_Tool546 = (void (*)(BYTE*))Detour(0x546bb0, Dx110() ? 17 : 16, (void*)d_Tool546); }
    strcpy_s(g_trName, nm); g_trMgr = off ? *(BYTE**)(Game() + off) : nullptr; g_trUntil = GetTickCount() + 9000; g_trCalls = 0; g_trArm = 1; Log("trace armed: %s mgr +0x%x = %p", nm, off, g_trMgr);
}
static void InstallChainHooks() {
    static bool done = false; if (done || !Supported()) return; done = true;
    t_fnP56abb0 = (decltype(t_fnP56abb0))Detour(0x56abb0, 14, (void*)d_fnP56abb0);
    t_fnP569980 = (decltype(t_fnP569980))Detour(0x569980, Dx110() ? 15 : 14, (void*)d_fnP569980);
    t_fnP563320 = (decltype(t_fnP563320))Detour(0x563320, 14, (void*)d_fnP563320);
    t_fnP519f60 = (decltype(t_fnP519f60))Detour(0x519f60, 19, (void*)d_fnP519f60);
    Log("chain hooks installed");
}
static void InstallRemoveLogging() {
    static bool done = false;
    if (done || !Supported()) return;
    done = true;
    t_RemoveBld = (RemoveFn_t)Detour(0x17b600, 15, d_RemoveBld);
    Log("remove logging detour: %p", t_RemoveBld);
}
// the game's "apply game parameters" (exe 0x355dd0 in build 26898154, G in rcx): sets G+0xd49a "settings changed"
// (achievements) when an edited value G+0xc8bc.. differs from the current one G+0x5d8..; logged with its caller
typedef void (*ApplySettings_t)(BYTE*);
static ApplySettings_t t_ApplySettings = nullptr;
static void d_ApplySettings(BYTE* G) {
    static const int pairs[][2] = { { 0x5d8, 0xc8bc }, { 0x5dc, 0xc8e4 }, { 0x5e0, 0xc8e8 }, { 0x5e4, 0xc8ec }, { 0x5e8, 0xc8c0 }, { 0x5ec, 0xc8c4 },
        { 0x5f0, 0xc8c8 }, { 0x5f4, 0xc8cc }, { 0x5f8, 0xc8d0 }, { 0x5fc, 0xc8d4 }, { 0x604, 0xc8dc }, { 0x608, 0xc8e0 } };
    char d[400] = ""; size_t n = 0;
    for (auto& q : pairs) { const int c = *(int*)(G + q[0]), e = *(int*)(G + q[1]); if (c != e && n < sizeof(d) - 40) n += snprintf(d + n, sizeof(d) - n, " +%x %d->%d", q[0], c, e); }
    if (G[0x1450a] != G[0xc8f2] && n < sizeof(d) - 40) n += snprintf(d + n, sizeof(d) - n, " +1450a %d->%d", G[0x1450a], G[0xc8f2]);
    if (G[0x1450b] != G[0xc8f1] && n < sizeof(d) - 40) n += snprintf(d + n, sizeof(d) - n, " +1450b %d->%d", G[0x1450b], G[0xc8f1]);
    Log("game parameters applied (caller exe+0x%llx), flag before %d, changed:%s", (unsigned long long)((BYTE*)_ReturnAddress() - Base()), G[0xd49a], n ? d : " none");
    t_ApplySettings(G);
}
void InstallApplySettingsLog() {
    static bool done = false;
    if (done || !Supported() || !NewBuild()) return;
    done = true;
    const BYTE want[] = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xd9 };   // push rbx; sub rsp, 20h; mov rbx, rcx
    if (memcmp(At(0x355dd0), want, sizeof(want))) { Log("apply-parameters detour: prologue differs, not installed"); return; }
    t_ApplySettings = (ApplySettings_t)Detour(0x355dd0, 16, (void*)d_ApplySettings);
    Log("apply-parameters detour: %p", (void*)t_ApplySettings);
}
// Rail signals, traced from the game's click handler (exe 0x43c5d0, build 26898154 only): the rail segment is split at
// one of its own polyline points (0x56abb0), the signal is created on the new node (0x43d580); 0x43e680 is a click on a
// signal - it cycles both ways -> one way -> the other way. Rail manager: +0x298 nodes, +0x2b0 segments; segment +8 its
// points (0x18 each); node +4 position, +0x28 its segments, +0xb8 the signal.
// dx, dz: the travel direction of a one-way signal (0, 0: both ways). 0 placed, 1 no track point near, 2 refused
static int SignalRaw(float x, float z, float dx, float dz, bool chain) {
    __try {
        if (!NewBuild() || At(0x56abb0)[0] != 0x48 || At(0x43d580)[3] != 0x55 || At(0x43e680)[4] != 0x08) return 2;
        BYTE* G = Game(); BYTE* m = *(BYTE**)(G + F(0xf908)); if (!m) return 2;
        BYTE** s = *(BYTE***)(m + 0x2b0), **se = *(BYTE***)(m + 0x2b8);
        int idx = -1, at = 0; float best = 2.5f * 2.5f;   // the second track of a double line is 6 m away
        for (int k = 0; s + k < se; ++k) {
            BYTE* p = *(BYTE**)(s[k] + 8); const int n = (int)((*(BYTE**)(s[k] + 0x10) - p) / 0x18);
            for (int i = 2; i <= n - 3; ++i) {
                const float* q = (const float*)(p + i * 0x18); const float d = (q[0] - x) * (q[0] - x) + (q[2] - z) * (q[2] - z);
                if (d < best) { best = d; idx = k; at = i; }
            }
        }
        if (idx < 0) return 1;
        const size_t was = *(BYTE***)(m + 0x2a0) - *(BYTE***)(m + 0x298);
        ((void (*)(BYTE*, int, int, int))(At(0x56abb0)))(m, idx, at, 0);
        BYTE** nb = *(BYTE***)(m + 0x298), **ne = *(BYTE***)(m + 0x2a0); if ((size_t)(ne - nb) != was + 1) return 2;
        BYTE* node = ne[-1];
        ((void (*)(BYTE*, BYTE*, bool, bool, bool))(At(0x43d580)))(G, node, chain, false, false);
        if (!*(BYTE**)(node + 0xb8)) return 2;
        if (dx != 0 || dz != 0) {   // one way: which click depends on the side the node's first segment lies on
            BYTE* sg = **(BYTE***)(node + 0x28); BYTE* p = *(BYTE**)(sg + 8); const int n = (int)((*(BYTE**)(sg + 0x10) - p) / 0x18);
            const float* n0 = (const float*)(node + 4), *a = (const float*)p, *b = (const float*)(p + (n - 1) * 0x18);
            const float* end = (a[0] - n0[0]) * (a[0] - n0[0]) + (a[2] - n0[2]) * (a[2] - n0[2]) > (b[0] - n0[0]) * (b[0] - n0[0]) + (b[2] - n0[2]) * (b[2] - n0[2]) ? a : b;
            const bool ahead = (end[0] - n0[0]) * dx + (end[2] - n0[2]) * dz > 0;
            for (int k = ahead ? 2 : 1; k > 0; --k) ((void (*)(BYTE*, BYTE*, bool, bool))(At(0x43e680)))(G, node, chain, false);
            Log("signal at %.0f %.0f: first segment %s, state %d", x, z, ahead ? "ahead" : "behind", *(int*)(*(BYTE**)(node + 0xb8) + 0x14));
        }
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 2; }
}
static void InstallPathLogging() {
    static bool done = false;
    if (done || !Supported()) return;
    done = true;
    t_PathUpdate = (P10)Detour(R(0x4fca80), 21, d_PathUpdate);
    t_PathStart  = (P10)Detour(R(0x4fbfd0), 15, d_PathStart);
    t_PathCommit = (P10)Detour(R(0x518a10), 19, d_PathCommit);
    Log("path logging detours: %p %p %p", t_PathUpdate, t_PathStart, t_PathCommit);
}
} // namespace gx

// one-way roads (user 2026-12-02): the road piece's int at +0x1bc - 0 both ways, 1 from its first point to its last,
// 2 back (written on built pieces, the game drew the one-way arrows on asphalt and one-lane roads both ways, gravel shows
// none - in game 2026-12-02; the script struct Road names it nOneWay)
static int ApplyOneWays(const std::vector<InstantJob>& jobs) {
    bool any = false; for (auto& j : jobs) any |= j.kind == 1 && j.oneWay && !j.mgr; if (!any) return 0;
    BYTE* m = *(BYTE**)(gx::Game() + gx::F(0xf7a0)); if (!m) return 0;
    BYTE* v[2]; if (!ReadMem(m + 0x2b0, v, 16) || !v[0] || v[1] <= v[0]) return 0;
    // the game joins the pieces of one line at nodes of two (a ramp of 6 pieces became one): a job belongs to the game
    // piece whose curve passes within 3 m of both its ends; the direction from the order of the ends along the curve
    // (+0x1bc 1 runs along the curve's points)
    auto onPoly = [](const std::vector<V3>& P, const V3& q, float& at) {
        float bd = 1e9f, acc = 0; at = 0;
        for (size_t k = 0; k + 1 < P.size(); ++k) {
            float dx = P[k + 1].x - P[k].x, dz = P[k + 1].z - P[k].z, l2 = dx * dx + dz * dz, l = sqrtf(l2);
            float t = l2 > 1e-6f ? std::clamp(((q.x - P[k].x) * dx + (q.z - P[k].z) * dz) / l2, 0.0f, 1.0f) : 0;
            float d = hypotf(P[k].x + dx * t - q.x, P[k].z + dz * t - q.z);
            if (d < bd) { bd = d; at = acc + l * t; }
            acc += l;
        }
        return bd;
    };
    int set = 0, pieces = 0;
    std::vector<char> used(jobs.size(), 0);
    for (BYTE* it = v[0]; it < v[1]; it += 8) {
        BYTE* e; if (!ReadMem(it, &e, 8) || !e) continue;
        std::vector<V3> P; if (!ReadPiece(e, P) || P.size() < 2) continue;
        BYTE* nd[2] = {}; ReadMem(e + 0x20, nd, 16);
        for (int k = 0; k < 2; ++k) { V3 np; if (!nd[k] || !ReadMem(nd[k] + 4, &np, 12)) continue;
            float da = hypotf(P.front().x - np.x, P.front().z - np.z), db = hypotf(P.back().x - np.x, P.back().z - np.z);
            if (std::min(da, db) > 0.2f && std::min(da, db) < 30) { if (da < db) P.insert(P.begin(), np); else P.push_back(np); } }
        int val = 0, votes = 0;
        for (size_t i = 0; i < jobs.size(); ++i) {
            const InstantJob& j = jobs[i]; if (j.kind != 1 || !j.oneWay || j.mgr) continue;
            float ta, tb; if (onPoly(P, j.a, ta) > 3 || onPoly(P, j.b, tb) > 3 || fabsf(tb - ta) < 1) continue;
            int vj = (tb > ta) == (j.oneWay == 1) ? 1 : 2;
            if (val && vj != val) { val = -1; break; }   // two directions on one piece: left as it is
            val = vj; ++votes; used[i] = 1;
        }
        if (val > 0) { *(int*)(e + 0x1bc) = val; ++pieces; set += votes; }
    }
    int miss = 0; for (size_t i = 0; i < jobs.size(); ++i) if (jobs[i].kind == 1 && jobs[i].oneWay && !jobs[i].mgr && !used[i]) ++miss;
    Log("one-way: %d game pieces set from %d jobs, %d jobs found on no piece", pieces, set, miss);
    return pieces;
}
static std::vector<InstantJob> g_inst; static std::vector<int> g_instRes; static size_t g_instAt = 0; static std::mutex g_instMx;
// refused street / footpath pieces are tried once more at the end, in reverse order and drawn from the far end:
// one blocked piece made every following piece of the street start from a loose end, and the game refused them all
// (log v0.49: roads 72/99, each street broken from the first refusal on). From the far end they join the cross street.
static V3* g_lastJobB = nullptr; static int* g_lastJobCode = nullptr; static size_t* g_lastJobAt = nullptr;   // the last line job (arcs continue it)
static size_t g_instN = 0; static std::vector<size_t> g_instOrig; static bool g_instRetried = false;
static std::atomic<bool> g_instBusy{ false };
static std::atomic<bool> g_dumpTools{ false };
static char g_dbgTool[96] = ""; static std::atomic<bool> g_dbgToolSet{ false };
bool InstantSupported() { return gx::Supported(); }
// Order of the tool records = order the game loaded its building types = order of the build menu.
static bool ReadToolNames(std::vector<std::string>& out) {
    __try {
        BYTE* G = gx::Game();
        BYTE* b = *(BYTE**)(G + gx::F(0xd280)); BYTE* e = *(BYTE**)(G + gx::F(0xd288));
        if (!b || e <= b || (e - b) / 0x2d0 > 20000) return false;
        for (; b < e; b += 0x2d0) { char nm[64]; strncpy(nm, (const char*)b, 63); nm[63] = 0; out.emplace_back(nm); }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// debug (DistrictPlanner.tooldump "name name ..."): the game's tool records of those names as hex, and every tool
// name that contains one of them - to learn the build menu group of a house and the tool names of DLC buildings
void DumpToolRecords(const std::vector<std::string>& want) {
    {
        BYTE* G = gx::Game(); BYTE* b = nullptr; BYTE* e = nullptr;
        if (!G || !ReadMem(G + gx::F(0xd280), &b, 8) || !ReadMem(G + gx::F(0xd288), &e, 8) || !b || e <= b) return;
        int idx = 0;
        static BYTE rec[0x2d0];
        for (; b < e; b += 0x2d0, ++idx) {
            if (!ReadMem(b, rec, 0x2d0)) continue;
            char nm[64]; memcpy(nm, rec, 63); nm[63] = 0;
            std::string low = nm; for (auto& c : low) c = (char)tolower((unsigned char)c);
            for (auto& w : want) {
                if (low.find(w) == std::string::npos) continue;
                Log("tool %d '%s'", idx, nm);
                if (low != w) break;
                for (int o = 0; o < 0x2d0; o += 32) {
                    char line[200]; int n = snprintf(line, sizeof(line), "  +%03x:", o);
                    for (int k = 0; k < 32; k += 4) n += snprintf(line + n, sizeof(line) - n, " %08x", *(unsigned*)(rec + o + k));
                    Log("%s", line);
                }
                break;
            }
        }
    }
}
// the game's tree tools (build menu "Trees": tree_beech, tree_pine, tree_bush, ...) and the forest types each one plants
// (tool record +0x98..+0xa0); debug flag DistrictPlanner.treetools logs the raw list
bool TreeTools(std::vector<std::pair<std::string, std::vector<std::string>>>& out, bool log) {
    out.clear();
    if (!gx::Supported()) return false;
    BYTE* G = gx::Game(); BYTE* b = nullptr; BYTE* e = nullptr;
    if (!ReadMem(G + gx::F(0xd280), &b, 8) || !ReadMem(G + gx::F(0xd288), &e, 8) || !b || e <= b || (e - b) / 0x2d0 > 20000) return false;
    std::vector<std::string> types = TreeTypes();
    for (; b < e; b += 0x2d0) {
        char nm[64] = {}; if (!ReadMem(b, nm, 63)) continue;
        std::string n = nm;
        bool tree = n.rfind("tree_", 0) == 0 || n.find("kriak") != std::string::npos || n.rfind("afg", 0) == 0 || n.rfind("fjord_", 0) == 0 || n.rfind("jungle_", 0) == 0;
        if (!tree) continue;
        BYTE* v[2] = {}; if (!ReadMem(b + 0x98, v, 16) || !v[0] || v[1] <= v[0] || v[1] - v[0] > 0x1000) continue;
        std::vector<std::string> kinds;
        size_t len = v[1] - v[0];
        if (log) { unsigned w[16] = {}; ReadMem(v[0], w, std::min<size_t>(len, 64)); Log("TREETOOL %s: %zu bytes: %08x %08x %08x %08x %08x %08x %08x %08x", nm, len, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]); }
        // elements: 0x40-byte records, the forest type name as a C string at the start (in game 2026-11-30)
        for (size_t o = 0; o + 0x40 <= len; o += 0x40) { char t[49] = {}; if (ReadMem(v[0] + o, t, 48) && t[0]) kinds.push_back(t); }
        if (log) { std::string k; for (auto& x : kinds) k += " " + x; Log("TREETOOL %s ->%s", nm, k.c_str()); }
        out.push_back({ n, kinds });
    }
    return !out.empty();
}
bool ReplacedTypes(std::vector<std::string>& out) {
    out.clear();
    if (!gx::Supported()) return false;
    BYTE* G = gx::Game(); BYTE* b = nullptr; BYTE* e = nullptr;
    if (!ReadMem(G + gx::F(0xd280), &b, 8) || !ReadMem(G + gx::F(0xd288), &e, 8) || !b || e <= b || (e - b) / 0x2d0 > 20000) return false;
    for (; b < e; b += 0x2d0) {
        char nm[64] = {}; void* repl = nullptr;
        if (!ReadMem(b, nm, 63) || !ReadMem(b + 0x60, &repl, 8) || !repl || !nm[0] || strncmp(nm, "MIRRORZ_", 8) == 0) continue;
        std::string k = nm; for (auto& c : k) c = (char)tolower((unsigned char)c);
        out.push_back(k);
    }
    return true;
}
int ToolOrder(const std::string& id) {
    static std::map<std::string, int> order; static bool ok = false;
    if (!ok) {
        if (!gx::Supported()) return -1;
        std::vector<std::string> n;
        if (!ReadToolNames(n) || n.size() < 100) return -1;
        for (size_t i = 0; i < n.size(); ++i) { std::string k = n[i]; for (auto& c : k) c = (char)tolower((unsigned char)c); order.emplace(k, (int)i); }
        ok = true; Log("tool order: %d tools", (int)n.size());
    }
    std::string k = id; for (auto& c : k) c = (char)tolower((unsigned char)c);
    auto it = order.find(k);
    return it == order.end() ? -1 : it->second;
}
static std::vector<std::pair<float, float>> g_instH;      // a tunnel job's end heights as built (absolute): chosen by the probes in the job loop
static int g_repairBudget = 1500;      // probes left for the driveway repairs of the current build
void QueueInstant(const std::vector<InstantJob>& jobs) {
    std::lock_guard<std::mutex> l(g_instMx);
    if (jobs.size() > 300) { g_repairBudget = 1500; gx::g_probeBudget = 6000; gx::g_probeBudgetAt = GetTickCount(); }   // a new whole build (retry batches keep what is left)
    g_instH.assign(jobs.size(), { NAN, NAN });
    g_inst = jobs; g_instRes.assign(jobs.size(), -999); g_instAt = 0; g_instN = jobs.size(); g_instOrig.clear(); g_instRetried = false; g_instBusy = !jobs.empty();
    Log("instant build: %d jobs queued", (int)jobs.size());
}
bool InstantBusy() { if (g_instBusy) return true; std::lock_guard<std::mutex> l(g_treeMx); return !g_treeQ.empty(); }
static void TreeResult(size_t slot, int code) { std::lock_guard<std::mutex> l(g_instMx); if (slot < g_instRes.size()) g_instRes[slot] = code; }
void InstantResults(std::vector<int>& codes) { std::lock_guard<std::mutex> l(g_instMx); codes = g_instRes; }
bool InstantTunnelHeights(size_t at, float& ya, float& yb) { std::lock_guard<std::mutex> l(g_instMx); if (at >= g_instH.size() || std::isnan(g_instH[at].first)) return false; ya = g_instH[at].first; yb = g_instH[at].second; return true; }
// Runs on the game's own update thread (from one of its per-frame input polls).
static bool RoadRepair(V3 at, int roadType);
static bool PedRepair(V3 at, int pathType, int want);
// Access street (job kind 7): from a loose street end at `a` to the end of a game road within 400 m. The nearest
// ends are tried in turn; every piece (<= 50 m) is asked of the game first (probe), and only a way the game accepts
// as a whole is built - a half-built access would leave a dead stub.
static std::vector<std::pair<V3, V3>> g_pendingCross;   // footpath stretches to put back over a street still being built
struct PendingAccess { std::vector<V3> pts; int roadType; std::vector<std::pair<V3, V3>> opened; DWORD since; };
static std::vector<PendingAccess> g_pendingAccess;      // ways waiting for their footpath stretches to be taken away
static bool StretchGone(const std::pair<V3, V3>& o) {
    V3 m{ (o.first.x + o.second.x) / 2, 0, (o.first.z + o.second.z) / 2 };
    std::vector<std::vector<V3>> M; ListNetLines(0xf968, M);
    for (auto& l : M) for (size_t k = 0; k + 1 < l.size(); ++k) {
        float dx = l[k + 1].x - l[k].x, dz = l[k + 1].z - l[k].z, l2 = dx * dx + dz * dz;
        float t = l2 > 0 ? std::clamp(((m.x - l[k].x) * dx + (m.z - l[k].z) * dz) / l2, 0.0f, 1.0f) : 0;
        if (hypotf(l[k].x + dx * t - m.x, l[k].z + dz * t - m.z) < 1.5f) return false;
    }
    return true;
}
static void PendingAccessTick() {
    static DWORD last = 0;
    if (g_pendingAccess.empty() || GetTickCount() - last < 5000) return;
    last = GetTickCount();
    std::vector<PendingAccess> left;
    for (auto& pa : g_pendingAccess) {
        bool gone = true; for (auto& o : pa.opened) gone = gone && StretchGone(o);
        bool late = GetTickCount() - pa.since > 600000;
        if (!gone && !late) { left.push_back(pa); continue; }
        const char* tn = pa.roadType < 0 ? "road_mud" : pa.roadType == 0 ? "road_gravel" : pa.roadType == 2 ? "road_asphaltside" : "road_asphalt";
        bool ok = gone;
        for (size_t i = 0; i + 1 < pa.pts.size() && ok; ++i) ok = gx::LineProbe(0xf7a0, pa.roadType, 0, -20, tn, pa.pts[i], pa.pts[i + 1]);
        int built = 0;
        if (ok) for (size_t i = 0; i + 1 < pa.pts.size(); ++i) built += gx::LineRaw(0xf7a0, pa.roadType, 0, -20, tn, pa.pts[i], pa.pts[i + 1]) == 1;
        bool full = ok && built == (int)pa.pts.size() - 1;
        Log("access street (after the footpaths were opened, %lu s): %s, %d of %d pieces built", (GetTickCount() - pa.since) / 1000,
            !gone ? "the stretches were not taken away in 10 min" : !ok ? "refused by the probe" : full ? "BUILT" : "partly built", built, (int)pa.pts.size() - 1);
        diag::Count("build.access_delayed", full);
        for (auto& o : pa.opened) {                       // the footpath back: over the street as a crossing, or as it was
            int r2 = gx::LineRaw(0xf968, 0, 0, -20, "pedestrianway", o.first, o.second);
            Log("footpath stretch %.1f %.1f -> %.1f %.1f put back%s: %s", o.first.x, o.first.z, o.second.x, o.second.z, full ? " over the street" : "", r2 == 1 ? "yes" : "waits");
            if (r2 != 1) g_pendingCross.push_back(o);
        }
    }
    g_pendingAccess.swap(left);
}
static void PendingCrossTick() {
    PendingAccessTick();
    static DWORD last = 0;
    if (g_pendingCross.empty() || GetTickCount() - last < 30000) return;
    last = GetTickCount();
    std::vector<std::pair<V3, V3>> left;
    for (auto& o : g_pendingCross) {
        int r = gx::LineRaw(0xf968, 0, 0, -20, "pedestrianway", o.first, o.second);
        if (r == 1) Log("footpath crossing %.1f %.1f -> %.1f %.1f built (the street is finished)", o.first.x, o.first.z, o.second.x, o.second.z); else left.push_back(o);
    }
    g_pendingCross.swap(left);
}
static int AccessRoad(V3 a, V3 back, int roadType) {
    const char* tn = roadType < 0 ? "road_mud" : roadType == 0 ? "road_gravel" : roadType == 2 ? "road_asphaltside" : "road_asphalt";
    std::vector<std::vector<V3>> L; ListNetLines(0xf7a0, L);
    {   // the zone street end already shares a node with a game road (the snap joined them while building): done
        int n = 0; V3 at{};
        for (auto& l : L) for (int k = 0; k < 2 && l.size() >= 2; ++k) { const V3& p = k ? l.back() : l.front(); if (hypotf(p.x - a.x, p.z - a.z) < 3) { ++n; at = p; } }
        if (n >= 2) { Log("access street from %.0f %.0f: already joined to a game road at %.0f %.0f (%d pieces meet there)", a.x, a.z, at.x, at.z, n); return 1; }
    }
    float dl = hypotf(a.x - back.x, a.z - back.z);
    V3 dir0 = dl > 0.1f ? V3{ (a.x - back.x) / dl, 0, (a.z - back.z) / dl } : V3{ 1, 0, 0 };
    // targets: points every 4 m on the game's roads, 12..400 m away and ahead of the street end (the zone's own streets
    // lie behind it); the game makes a T-junction where a street meets the middle of a road (as the driveways do)
    // other game lines (footpaths, pipes, wires, other roads): a way crossing one is refused by the game, so such a
    // way is dropped before the probe
    std::vector<std::pair<V3, V3>> obst;
    for (int mo : { 0xf7a8, 0xf8b0, 0xf908, 0xfa18, 0xfa20, 0xfa98, 0xfaf0 }) {
        std::vector<std::vector<V3>> M; ListNetLines(mo, M);
        for (auto& l : M) for (size_t k = 0; k + 1 < l.size(); ++k)
            if (hypotf(l[k].x - a.x, l[k].z - a.z) < 500) obst.push_back({ l[k], l[k + 1] });
    }
    // footpaths (mgr 0xf968): a street may not cross one, so a way crossing one at >= 45 deg gets the footpath's
    // stretch (+-7 m) taken out, the street built, and the footpath put back over it as a crossing
    std::vector<std::pair<V3, V3>> foot;
    {   std::vector<std::vector<V3>> M; ListNetLines(0xf968, M);
        for (auto& l : M) for (size_t k = 0; k + 1 < l.size(); ++k)
            if (hypotf(l[k].x - a.x, l[k].z - a.z) < 500) foot.push_back({ l[k], l[k + 1] }); }
    struct FootX { V3 p, d; };
    auto footCross = [&](const std::vector<V3>& pts, std::vector<FootX>& xs) {
        xs.clear();
        for (size_t i = 0; i + 1 < pts.size(); ++i) for (auto& o : foot) {
            V3 p = pts[i], q = pts[i + 1];
            float rx = q.x - p.x, rz = q.z - p.z, sx = o.second.x - o.first.x, sz = o.second.z - o.first.z, den = rx * sz - rz * sx;
            if (fabsf(den) < 1e-6f) continue;
            float t = ((o.first.x - p.x) * sz - (o.first.z - p.z) * sx) / den, u = ((o.first.x - p.x) * rz - (o.first.z - p.z) * rx) / den;
            if (t <= 0 || t >= 1 || u <= 0 || u >= 1) continue;
            float sl = hypotf(sx, sz), c = fabsf(rx * sx + rz * sz) / std::max(1e-3f, hypotf(rx, rz) * sl);
            if (c > 0.71f) return false;
            xs.push_back({ { p.x + rx * t, 0, p.z + rz * t }, { sx / sl, 0, sz / sl } });
        }
        return xs.size() <= 4;
    };
    auto crosses = [&](V3 p, V3 q) {
        auto cr = [](float ax, float az, float bx, float bz, float cx, float cz) { return (bx - ax) * (cz - az) - (bz - az) * (cx - ax); };
        for (auto& o : obst) {
            float d1 = cr(p.x, p.z, q.x, q.z, o.first.x, o.first.z), d2 = cr(p.x, p.z, q.x, q.z, o.second.x, o.second.z);
            float d3 = cr(o.first.x, o.first.z, o.second.x, o.second.z, p.x, p.z), d4 = cr(o.first.x, o.first.z, o.second.x, o.second.z, q.x, q.z);
            if ((d1 > 0) != (d2 > 0) && (d3 > 0) != (d4 > 0)) {
                // a steep crossing (>= 60 deg) is left to the probe: the game may make a crossing there
                float ux = q.x - p.x, uz = q.z - p.z, vx = o.second.x - o.first.x, vz = o.second.z - o.first.z;
                float c = fabsf(ux * vx + uz * vz) / std::max(1e-3f, hypotf(ux, uz) * hypotf(vx, vz));
                if (c > 0.5f) return true;
            }
        }
        return false;
    };
    int crossDrops = 0;
    struct Tg { float first; V3 second; bool deadEnd; V3 W; };
    std::vector<Tg> T;
    std::vector<V3> nodes;                                    // road piece ends: a new junction is kept 15 m off them
    for (auto& l : L) if (l.size() >= 2) { nodes.push_back(l.front()); nodes.push_back(l.back()); }
    int nearNode = 0;
    for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) {
        float dx = l[k + 1].x - l[k].x, dz = l[k + 1].z - l[k].z, len = hypotf(dx, dz);
        for (float t = 0; t <= len; t += 4) {
            V3 p{ l[k].x + dx * t / std::max(len, 0.01f), 0, l[k].z + dz * t / std::max(len, 0.01f) };
            float d = hypotf(p.x - a.x, p.z - a.z);
            if (d < 12 || d > 400) continue;
            if (((p.x - a.x) * dir0.x + (p.z - a.z) * dir0.z) / d < -0.2f) continue;
            bool byNode = false; for (auto& q : nodes) if (hypotf(q.x - p.x, q.z - p.z) < 15) { byNode = true; break; }
            if (byNode) { ++nearNode; continue; }
            T.push_back({ d, p, false, {} });
        }
    }
    for (auto& l : L) for (int k = 0; k < 2 && l.size() >= 2; ++k) {   // dead ends: continue the road from its end
        const V3& p = k ? l.back() : l.front(); const V3& q = k ? l[l.size() - 2] : l[1];
        int n = 0; for (auto& m : L) if (m.size() >= 2) n += (hypotf(m.front().x - p.x, m.front().z - p.z) < 1) + (hypotf(m.back().x - p.x, m.back().z - p.z) < 1);
        float d = hypotf(p.x - a.x, p.z - a.z), ql = hypotf(p.x - q.x, p.z - q.z);
        if (n != 1 || d < 12 || d > 400 || ql < 0.1f) continue;
        V3 out{ (p.x - q.x) / ql, 0, (p.z - q.z) / ql };
        T.push_back({ d * 0.8f, p, true, { p.x + out.x * 25, 0, p.z + out.z * 25 } });   // a little preferred over a T
    }
    std::sort(T.begin(), T.end(), [](const Tg& x, const Tg& y) { return x.first < y.first; });
    // the first piece continues the zone street straight (a kink where a new piece meets a street end is refused),
    // then the way turns at most 10 deg per 20 m
    const float maxTurn = 10.0f * 3.14159265f / 180.0f, step = 20;
    auto angle = [](V3 u, V3 v) { return atan2f(u.x * v.z - u.z * v.x, u.x * v.x + u.z * v.z); };
    int tried = 0, probes = 0, removals = 0;
    std::vector<V3> done;                                     // targets already tried (skip neighbours within 15 m)
    for (auto& tg : T) {
        if (tried >= 80) break;
        bool closeTo = false; for (auto& q : done) if (hypotf(q.x - tg.second.x, q.z - tg.second.z) < 15) closeTo = true;
        if (closeTo) continue;
        done.push_back(tg.second); ++tried;
        V3 E = tg.second;
        // the way: smooth (<= 25 deg per 20 m) straight at the target, or round an obstacle (water, a line) through a
        // point beside the middle of the straight line (+-30 / +-60 m); the game's probe decides
        auto smooth = [&](std::vector<V3>& pts, V3& pos, V3& dir, V3 goal, bool last) {
            for (int it = 0; it < 40; ++it) {
                V3 to{ goal.x - pos.x, 0, goal.z - pos.z }; float dist = hypotf(to.x, to.z);
                if (dist < step * 1.5f && (!last || fabsf(angle(dir, to)) < 0.6f)) break;
                float t = std::clamp(angle(dir, to), -maxTurn, maxTurn), c = cosf(t), sn = sinf(t);
                dir = { dir.x * c - dir.z * sn, 0, dir.x * sn + dir.z * c };
                pos = { pos.x + dir.x * step, 0, pos.z + dir.z * step }; pts.push_back(pos);
            }
        };
        // first: one arc - the game bends a piece that starts on a street end to continue that street (the start keeps the
        // direction it copies from the attached piece), so a single piece from the zone end to the target leaves the zone
        // street without a kink
        // a dead end close by: one straight piece from end to end, as a player would drag it
        if (tg.deadEnd && tg.first <= 70) {
            ++probes; bool okD = gx::LineProbe(0xf7a0, roadType, 0, -20, tn, a, E);
            int rD = okD ? gx::LineRaw(0xf7a0, roadType, 0, -20, tn, a, E) : 0;
            Log("access street %.0f %.0f -> road end %.0f %.0f straight (%.0f m): %s", a.x, a.z, E.x, E.z, tg.first, !okD ? "refused by the probe" : rD == 1 ? "BUILT" : "passed the probe, refused on commit");
            if (rD == 1) return 1;
        }
        if (tg.first <= 160 && !tg.deadEnd) {
            gx::g_curveNow = true;
            ++probes; bool okA = gx::LineProbe(0xf7a0, roadType, 0, -20, tn, a, E);
            int rA = okA ? gx::LineRaw(0xf7a0, roadType, 0, -20, tn, a, E) : 0;
            gx::g_curveNow = false;
            if (tried <= 6) Log("access street arc %.0f %.0f -> road at %.0f %.0f (%.0f m): %s", a.x, a.z, E.x, E.z, tg.first, !okA ? "refused by the probe" : rA == 1 ? "BUILT" : "passed the probe, refused on commit");
            if (rA == 1) return 1;
        }
        bool builtAll = false, stop = false;
        for (float off : { 0.0f, 30.0f, -30.0f, 60.0f, -60.0f, 90.0f, -90.0f, 120.0f, -120.0f }) {
            std::vector<V3> pts{ a }; V3 pos{ a.x + dir0.x * step, 0, a.z + dir0.z * step }, dir = dir0;
            pts.push_back(pos);
            if (off != 0) {
                float dx = E.x - a.x, dz = E.z - a.z, dd = hypotf(dx, dz);
                V3 M{ (a.x + E.x) / 2 - dz / dd * off, 0, (a.z + E.z) / 2 + dx / dd * off };
                smooth(pts, pos, dir, M, false);
            }
            if (tg.deadEnd) { smooth(pts, pos, dir, tg.W, false); pts.push_back(tg.W); pos = tg.W; }
            else smooth(pts, pos, dir, E, true);
            pts.push_back(E);
            if (pts.size() >= 3 && hypotf(pts.back().x - pts[pts.size() - 2].x, pts.back().z - pts[pts.size() - 2].z) < 9.5f) pts.erase(pts.end() - 2);
            if (pts.size() < 2 || pts.size() > 30) continue;
            bool hit = false; for (size_t i = 0; i + 1 < pts.size() && !hit; ++i) hit = crosses(pts[i], pts[i + 1]);
            if (hit) { ++crossDrops; continue; }
            std::vector<FootX> xs;
            if (!footCross(pts, xs)) { ++crossDrops; continue; }
            std::vector<std::pair<V3, V3>> opened;
            auto putBack = [&]() { for (auto& o : opened) { int r2 = gx::LineRaw(0xf968, 0, 0, -20, "pedestrianway", o.first, o.second); Log("footpath stretch %.1f %.1f -> %.1f %.1f put back: %s", o.first.x, o.first.z, o.second.x, o.second.z, r2 == 1 ? "yes" : "NO - left open"); } };
            bool ok = true; size_t badAt = 0;
            for (size_t i = 0; i + 1 < pts.size() && ok; ++i) { ++probes; ok = gx::LineProbe(0xf7a0, roadType, 0, -20, tn, pts[i], pts[i + 1]); if (!ok) badAt = i; }
            if (!ok && tried <= 2) {     // which game line runs near the refused piece
                V3 m{ (pts[badAt].x + pts[badAt + 1].x) / 2, 0, (pts[badAt].z + pts[badAt + 1].z) / 2 };
                std::string what;
                for (int mo : { 0xf7a0, 0xf7a8, 0xf800, 0xf858, 0xf8b0, 0xf908, 0xf968, 0xf9c0, 0xfa18, 0xfa20, 0xfa98, 0xfaf0 }) {
                    std::vector<std::vector<V3>> M; ListNetLines(mo, M); int hits = 0;
                    for (auto& l : M) for (size_t k = 0; k + 1 < l.size(); ++k) {
                        float dx = l[k + 1].x - l[k].x, dz = l[k + 1].z - l[k].z, l2 = dx * dx + dz * dz;
                        float t = l2 > 0 ? std::clamp(((m.x - l[k].x) * dx + (m.z - l[k].z) * dz) / l2, 0.0f, 1.0f) : 0;
                        if (hypotf(l[k].x + dx * t - m.x, l[k].z + dz * t - m.z) < 15) ++hits;
                    }
                    if (hits) { char b[40]; snprintf(b, sizeof(b), " mgr+0x%x:%d", mo, hits); what += b; }
                }
                Log("access street: lines within 15 m of %.0f %.0f:%s, terrain %.1f m", m.x, m.z, what.empty() ? " none" : what.c_str(), TerrainHeight(m.x, m.z));
            }
            // opening footpaths is OFF unless the file DistrictPlanner.openfootpaths exists: in the 2026-11-28 tests the marked
            // stretches were never taken away in 10 min and could not be put back - it would leave holes in a real game
            static const bool openFoot = GetFileAttributesW((GameDir() + L"DistrictPlanner.openfootpaths").c_str()) != INVALID_FILE_ATTRIBUTES;
            if (!ok && !xs.empty() && removals < 3 && openFoot) {          // refused with footpaths in the way: open them, the street follows later
                for (auto& x : xs) {
                    V3 s1{ x.p.x - x.d.x * 7, 0, x.p.z - x.d.z * 7 }, s2{ x.p.x + x.d.x * 7, 0, x.p.z + x.d.z * 7 };
                    if (gx::LineRemove(0xf968, s1, s2) == 1) opened.push_back({ s1, s2 });
                }
                ++removals;
                if (opened.size() == xs.size()) {
                    g_pendingAccess.push_back({ pts, roadType, opened, GetTickCount() });
                    Log("access street %.0f %.0f -> road at %.0f %.0f: refused with %d footpath(s) in the way - stretches marked for removal, the street follows when they are gone", a.x, a.z, E.x, E.z, (int)opened.size());
                    return 2;
                }
                putBack(); opened.clear();
            }
            if (!ok) { if (tried <= 6) Log("access street to %s at %.0f %.0f (%.0f m, side %+.0f m): piece %d of %d refused (%.0f %.0f -> %.0f %.0f), result code %d", tg.deadEnd ? "road end" : "road", E.x, E.z, tg.first, off, (int)badAt + 1, (int)pts.size() - 1, pts[badAt].x, pts[badAt].z, pts[badAt + 1].x, pts[badAt + 1].z, *(int*)(gx::Game() + gx::F(0x11a10))); continue; }
            int built = 0;
            for (size_t i = 0; i + 1 < pts.size(); ++i) built += gx::LineRaw(0xf7a0, roadType, 0, -20, tn, pts[i], pts[i + 1]) == 1;
            for (auto& o : opened) {                          // the footpath back over the new street: a crossing (needs the street finished)
                int r2 = gx::LineRaw(0xf968, 0, 0, -20, "pedestrianway", o.first, o.second);
                Log("footpath crossing over the access street %.1f %.1f -> %.1f %.1f: %s", o.first.x, o.first.z, o.second.x, o.second.z, r2 == 1 ? "built" : "waits for the street");
                if (r2 != 1) g_pendingCross.push_back(o);
            }
            Log("access street %.0f %.0f -> road at %.0f %.0f (%.0f m, side %+.0f m, %d pieces): %d built (%d probes)", a.x, a.z, E.x, E.z, tg.first, off, (int)pts.size() - 1, built, probes);
            builtAll = built == (int)pts.size() - 1; stop = true;
            break;
        }
        if (builtAll) return 1;
        if (stop) break;
    }
    Log("access street from %.0f %.0f: no way the game accepts (%d targets tried, %d probes, %d road points within 400 m, %d more skipped as closer than 15 m to a road node, %d ways dropped for crossing a game line)", a.x, a.z, tried, probes, (int)T.size(), nearNode, crossDrops);
    return 0;
}
// RE helper: DistrictPlanner.guidiff - which bytes of the game state flip with the "hide interface" key (snapshot,
// fake TOGGLE_GUI press, snapshot, press again, snapshot; logged: bytes that changed and came back).
static void GuiDiffTick() {
    static int stage = 0, wait = 0; static std::vector<BYTE> s0, s1;
    const size_t N = 0x20000;
    auto snap = [&](std::vector<BYTE>& v) { v.assign(N, 0); ReadMem(gx::Game(), v.data(), N); };
    if (stage == 0) {
        if (!DeleteFileW((GameDir() + L"DistrictPlanner.guidiff").c_str())) return;
        snap(s0); strcpy_s(g_fakeBtn, "TOGGLE_GUI"); g_fakeLeft = 1; stage = 1; wait = 90; return;
    }
    if (--wait > 0) return;
    if (stage == 1) { snap(s1); strcpy_s(g_fakeBtn, "TOGGLE_GUI"); g_fakeLeft = 1; stage = 2; wait = 90; return; }
    std::vector<BYTE> s2; snap(s2);
    int n = 0;
    for (size_t i = 0; i < N && n < 60; ++i)
        if (s0[i] == s2[i] && s1[i] != s0[i] && s0[i] <= 1 && s1[i] <= 1) { Log("GUIDIFF G+0x%zx: %d -> %d -> %d", i, s0[i], s1[i], s2[i]); ++n; }
    Log("GUIDIFF done, %d candidate bytes", n);
    stage = 0;
}
// The game's interface shown / hidden (the "hide interface" key, G): byte G+0xffc, 1 shown, 0 hidden - found with
// DistrictPlanner.guidiff in build 26898154 (2026-11-29). Counting TOGGLE_GUI presses went out of step: one real key
// press read as two (user: the mod stayed with the interface hidden and vanished when it came back).
bool GameGuiHiddenNow() {
    if (!gx::Supported() || !Ready()) return false;
    BYTE b = 1; if (!ReadMem(gx::Game() + 0xffc, &b, 1)) return false;
    bool h = b == 0;
    static bool last = false; if (h != last) { last = h; Log("game interface %s - the mod follows", h ? "hidden" : "shown"); }
    return h;
}
// RE helper: DistrictPlanner.blddump - every standing building's object (0x2400 bytes) and its type pointer to
// DistrictPlanner.blddump.bin: per record "BLD1", type name[64], pos x y z, raw bytes. Used to find progress /
// workers / construction fields by comparing finished buildings with fresh construction sites.
typedef V3* (*NodeVec_t)(void*, V3*);
static bool ReadWorldBld(BYTE* b, NodeVec_t gp, NodeVec_t gr, char* nm, V3& pos, float& yaw);
// Debug: DistrictPlanner.piecedump "mgrOffset n" - raw first 0x100 bytes of the first n pieces of a line network
// (looking for the field that tells water pipes from sewage pipes in the pipe manager G+0xfaf0)
static void PieceDumpTick() {
    std::wstring fn = GameDir() + L"DistrictPlanner.piecedump";
    FILE* f = _wfopen(fn.c_str(), L"r"); if (!f) return;
    int mo = 0xfaf0, n = 8; if (fscanf(f, "%x %d", &mo, &n) < 1) mo = 0xfaf0; fclose(f); DeleteFileW(fn.c_str());
    BYTE* m = *(BYTE**)(gx::Game() + gx::F(mo)); BYTE* v[2] = {};
    if (!m || !ReadMem(m + 0x2b0, v, 16) || !v[0] || v[1] <= v[0]) { Log("piecedump 0x%x: no pieces", mo); return; }
    int total = (int)((v[1] - v[0]) / 8); Log("piecedump 0x%x: %d pieces", mo, total);
    if (n < 0) {   // the last -n pieces (the newest), 0x400 bytes each as hex lines (road type search, 2026-12-01)
        for (int i = std::max(0, total + n); i < total; ++i) {
            BYTE* e = nullptr; static BYTE big[0x400]; if (!ReadMem(v[0] + i * 8, &e, 8) || !e) continue;
            memset(big, 0, sizeof(big)); ReadMem(e, big, sizeof(big));
            std::vector<V3> pts; ReadPiece(e, pts);
            Log("PX %d at %.0f %.0f", i, pts.empty() ? 0.f : pts[0].x, pts.empty() ? 0.f : pts[0].z);
            for (int o = 0; o < 0x400; o += 64) { char ln[200]; int w = 0; for (int q = 0; q < 64; ++q) w += snprintf(ln + w, sizeof(ln) - w, "%02x", big[o + q]); Log("PX %d +%03x %s", i, o, ln); }
        }
        return;
    }
    for (int i = 0; i < total && i < n; ++i) {
        BYTE* e = nullptr; BYTE buf[0x100]; if (!ReadMem(v[0] + i * 8, &e, 8) || !e || !ReadMem(e, buf, sizeof(buf))) continue;
        std::vector<V3> pts; ReadPiece(e, pts);
        Log("PD %d at %.0f %.0f", i, pts.empty() ? 0.f : pts[0].x, pts.empty() ? 0.f : pts[0].z);
        for (int o = 0; o < 0x100; o += 32) { const unsigned* q = (const unsigned*)(buf + o);
            Log("PD %d +%02x: %08x %08x %08x %08x %08x %08x %08x %08x", i, o, q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7]); }
        {   BYTE* c0 = *(BYTE**)(buf + 8); BYTE* c1 = *(BYTE**)(buf + 0x10); float cp[6];
            for (int k = 0; c0 && c0 + k * 0x18 < c1 && k < 3; ++k) if (ReadMem(c0 + k * 0x18, cp, 24)) Log("PD %d curve %d: %.2f %.2f %.2f | %.3f %.3f %.3f", i, k, cp[0], cp[1], cp[2], cp[3], cp[4], cp[5]);
            for (int e = 0; e < 2; ++e) { BYTE* nd = *(BYTE**)(buf + 0x20 + e * 8); unsigned nb[24];
                if (nd && ReadMem(nd, nb, sizeof(nb))) { float* f = (float*)nb;
                    Log("PD %d node%d: %08x | %.1f %.1f %.1f | %08x %08x %08x %08x %08x %08x %08x %08x | %08x %08x %08x %08x", i, e, nb[0], f[1], f[2], f[3], nb[4], nb[5], nb[6], nb[7], nb[8], nb[9], nb[10], nb[11], nb[12], nb[13], nb[14], nb[15]); } } }
    }
}
static void BldDumpTick() {
    if (!DeleteFileW((GameDir() + L"DistrictPlanner.blddump").c_str())) return;
    static NodeVec_t gp = nullptr, gr = nullptr;
    if (!gp) { HMODULE c3d = EngineModule(); gp = (NodeVec_t)GetProcAddress(c3d, "?GetPosition@C3D_NODE@@QEAA?AVC3DVECTOR3@@XZ"); gr = (NodeVec_t)GetProcAddress(c3d, "?GetRotation@C3D_NODE@@QEAA?AVC3DVECTOR3@@XZ"); }
    FILE* f = _wfopen((GameDir() + L"DistrictPlanner.blddump.bin").c_str(), L"wb"); if (!f) return;
    BYTE** v = *(BYTE***)(gx::Game() + gx::F(0x11b08)); BYTE** e = *(BYTE***)(gx::Game() + gx::F(0x11b10));
    int n = 0; static BYTE raw[0x2400];
    for (BYTE** it = v; it && it < e; ++it) {
        char nm[64] = {}; V3 pos{}; float yaw = 0;
        if (!*it || !ReadWorldBld(*it, gp, gr, nm, pos, yaw)) continue;
        memset(raw, 0, sizeof(raw)); ReadMem(*it, raw, sizeof(raw));
        fwrite("BLD1", 1, 4, f); fwrite(nm, 1, 64, f); fwrite(&pos, 4, 3, f); fwrite(raw, 1, sizeof(raw), f); ++n;
    }
    fclose(f); Log("blddump: %d buildings written", n);
}
// RE helper: DistrictPlanner.stagedump - construction stages (vector +0x610, records 0x21b8, entries at record+8:
// 16 bytes {resource*, float +8, float +0xc}) of 4 construction sites (+0xe58 = 1) and 4 finished buildings
// RE helper: DistrictPlanner.resdump - finds the resource list in G (a vector of pointers to objects starting with
// their name, e.g. "workers", "gravel") and writes every resource object (0x800 bytes) to DistrictPlanner.resdump.bin
static void ResDumpTick() {
    if (!DeleteFileW((GameDir() + L"DistrictPlanner.resdump").c_str())) return;
    BYTE* G = gx::Game();
    for (int off = 0; off < 0x20000; off += 8) {
        BYTE* p0 = nullptr; BYTE* p1 = nullptr; ReadMem(G + off, &p0, 8); ReadMem(G + off + 8, &p1, 8);
        if (!p0 || p1 <= p0 || (p1 - p0) % 8 || (p1 - p0) / 8 < 30 || (p1 - p0) / 8 > 400) continue;
        BYTE* first = nullptr; if (!ReadMem(p0, &first, 8) || !first) continue;
        char nm[16] = {}; if (!ReadMem(first, nm, 15)) continue;
        if (strcmp(nm, "workers") && strcmp(nm, "eletric") && strcmp(nm, "gravel")) continue;
        size_t n = (p1 - p0) / 8;
        Log("resdump: resource list at G+0x%x, %zu resources, first '%s'", off, n, nm);
        FILE* f = _wfopen((GameDir() + L"DistrictPlanner.resdump.bin").c_str(), L"wb"); if (!f) return;
        static BYTE raw[0x800];
        for (size_t k = 0; k < n; ++k) {
            BYTE* r = nullptr; ReadMem(p0 + k * 8, &r, 8); memset(raw, 0, sizeof(raw)); if (r) ReadMem(r, raw, sizeof(raw));
            fwrite(raw, 1, sizeof(raw), f);
        }
        fclose(f); return;
    }
    Log("resdump: no resource list found in G");
}
static void StageDumpTick() {
    if (!DeleteFileW((GameDir() + L"DistrictPlanner.stagedump").c_str())) return;
    BYTE** v = *(BYTE***)(gx::Game() + gx::F(0x11b08)); BYTE** e = *(BYTE***)(gx::Game() + gx::F(0x11b10));
    int nSite = 0, nDone = 0;
    for (BYTE** it = v; it && it < e; ++it) {
        BYTE* b = *it; if (!b) continue;
        BYTE act = 0; ReadMem(b + 0xe58, &act, 1);
        if (act ? nSite >= 4 : nDone >= 4) continue;
        BYTE* t = nullptr; ReadMem(b + 0x318, &t, 8); char nm[64] = {}; if (t) ReadMem(t, nm, 63);
        BYTE* s0 = nullptr; BYTE* s1 = nullptr; ReadMem(b + 0x610, &s0, 8); ReadMem(b + 0x618, &s1, 8);
        size_t ns = (s0 && s1 > s0) ? (size_t)(s1 - s0) / 0x21b8 : 0;
        if (ns == 0 && !act) continue;
        (act ? nSite : nDone)++;
        Log("STAGES %s '%s' %zu stages", act ? "SITE" : "DONE", nm, ns);
        for (size_t k = 0; k < ns && k < 8; ++k) {
            BYTE* rec = s0 + k * 0x21b8; float hdr[16] = {}; ReadMem(rec + 0x20, hdr, sizeof(hdr));
            BYTE* e0 = nullptr; BYTE* e1 = nullptr; ReadMem(rec + 8, &e0, 8); ReadMem(rec + 0x10, &e1, 8);
            size_t ne = (e0 && e1 > e0) ? (size_t)(e1 - e0) / 16 : 0;
            std::string line;
            for (size_t q = 0; q < ne && q < 10; ++q) {
                BYTE* res = nullptr; float a8 = 0, aC = 0; ReadMem(e0 + q * 16, &res, 8); ReadMem(e0 + q * 16 + 8, &a8, 4); ReadMem(e0 + q * 16 + 12, &aC, 4);
                char rn[40] = {}; if (res) ReadMem(res, rn, 39);
                char buf[96]; snprintf(buf, sizeof(buf), " %s %.2f/%.2f", rn, a8, aC); line += buf;
            }
            int iv[4] = {}; ReadMem(rec, iv, 8);
            Log("  stage %zu: %zu entries:%s | rec+0 %d | floats +0x20: %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f", k, ne, line.c_str(), iv[0], hdr[0], hdr[1], hdr[2], hdr[3], hdr[4], hdr[5], hdr[6], hdr[7]);
        }
        if (nSite >= 4 && nDone >= 4) break;
    }
}
// RE helper: DistrictPlanner.piecewatch - hardware write watch (all threads) on the piece lists' end pointers of the road (G+0xf840) and footpath
// (G+0xfa08) managers: logs the call chain of every write (who removes a piece), 30 lines
#include <tlhelp32.h>
static UINT64 g_pwAddr[2] = {}, g_pwLast[2] = {}; static bool g_pwAll = false;
static LONG CALLBACK PieceWatchVeh(EXCEPTION_POINTERS* ep) {
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
    if (!(ep->ContextRecord->Dr6 & 0xf)) return EXCEPTION_CONTINUE_SEARCH;
    static LONG n = 0; BYTE* b0 = (BYTE*)GetModuleHandleW(nullptr);
    UINT64 dr6 = ep->ContextRecord->Dr6; bool shrink = false;
    for (int i = 0; i < 2; ++i) if ((dr6 >> i) & 1) { UINT64 a = i ? g_pwAddr[1] : g_pwAddr[0]; if (!a) continue; UINT64 cur = *(UINT64*)a; if (cur < g_pwLast[i]) { UINT64 rv = (UINT64)((BYTE*)ep->ContextRecord->Rip - b0); if (rv != 0x56571f && rv != 0x56573c) shrink = true; } g_pwLast[i] = cur; }
    if ((shrink || g_pwAll) && InterlockedIncrement(&n) <= 40) { void* st[16]; USHORT c = RtlCaptureStackBackTrace(0, 16, st, nullptr); char buf[300]; int w = 0;
        for (USHORT i = 0; i < c && w < 270; ++i) w += snprintf(buf + w, sizeof(buf) - w, " %llx", (unsigned long long)((BYTE*)st[i] - b0));
        Log("PIECEWATCH dr6 %llx rip %llx chain:%s", (unsigned long long)ep->ContextRecord->Dr6, (unsigned long long)((BYTE*)ep->ContextRecord->Rip - b0), buf); }
    ep->ContextRecord->Dr6 = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static void PieceWatchArm() {
    static bool veh = false; if (!veh) { veh = true; AddVectoredExceptionHandler(1, PieceWatchVeh); }
    BYTE* G = gx::Game(); UINT64 addr[2] = { 0, 0 }; int offs[2] = { 0xf840, 0xfa08 }; int fld = 0x2b8, fld2 = 0x2b8;
    { std::wstring fw = GameDir() + L"DistrictPlanner.piecewatch.args"; if (FILE* f = _wfopen(fw.c_str(), L"r")) { fscanf(f, "%x %x %x", &offs[0], &fld, &fld2); fclose(f); DeleteFileW(fw.c_str()); offs[1] = offs[0]; g_pwAll = fld != 0x2b8; } }
    for (int i = 0; i < 2; ++i) { BYTE* m = *(BYTE**)(G + offs[i]); if (m) addr[i] = (UINT64)(m + (i ? fld2 : fld)); }
    for (int i = 0; i < 2; ++i) { g_pwAddr[i] = addr[i]; g_pwLast[i] = addr[i] ? *(UINT64*)addr[i] : 0; }
    DWORD me = GetCurrentThreadId(); int cnt = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); THREADENTRY32 te{}; te.dwSize = sizeof(te);
    if (snap != INVALID_HANDLE_VALUE && Thread32First(snap, &te)) do {
        if (te.th32OwnerProcessID != GetCurrentProcessId()) continue;
        HANDLE th = OpenThread(THREAD_ALL_ACCESS, FALSE, te.th32ThreadID); if (!th) continue;
        if (te.th32ThreadID != me) SuspendThread(th);
        CONTEXT c{}; c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
        if (GetThreadContext(th, &c)) { c.Dr0 = addr[0]; c.Dr1 = addr[1]; c.Dr6 = 0;
            c.Dr7 = (addr[0] ? (1ull | (1ull << 16) | (2ull << 18)) : 0) | (addr[1] ? ((1ull << 2) | (1ull << 20) | (2ull << 22)) : 0);
            if (SetThreadContext(th, &c)) ++cnt; }
        if (te.th32ThreadID != me) ResumeThread(th);
        CloseHandle(th);
    } while (Thread32Next(snap, &te));
    if (snap != INVALID_HANDLE_VALUE) CloseHandle(snap);
    Log("piece watch armed on %d threads: %llx %llx", cnt, addr[0], addr[1]);
}
// test: DistrictPlanner.piecetest "gameOffset index mode" - exe 0x56abb0(manager, index, mode, 0), what the game's own removal calls (mode 3 at 0x547822)
typedef void (*PieceRemove_t)(BYTE*, int, int, UINT64);
static int PieceCount(BYTE* m) { BYTE* v[2] = {}; ReadMem(m + 0x2b0, v, 16); return v[0] && v[1] >= v[0] ? (int)((v[1] - v[0]) / 8) : -1; }
// the game's own piece removal (what its building removal calls for the pieces tied to a building, 0x174ca0): exe 0x563b40(manager, index, 1, 0), build 26898154
typedef void (*PieceRemove2_t)(BYTE*, int, bool, UINT64);
typedef void (*PieceRemove3_t)(BYTE*, BYTE*, UINT64, UINT64, UINT64);
typedef void (*PieceRemove4_t)(BYTE*, BYTE*);
static bool PieceRemoveSafe(BYTE* m, int idx, int mode, int cnt) { __try { for (int k = 0; k < cnt; ++k) { if (mode == 11) { BYTE** v0 = *(BYTE***)(m + 0x2b0); BYTE** v1 = *(BYTE***)(m + 0x2b8); int ii = idx - k; if (v0 && ii >= 0 && v0 + ii < v1) ((PieceRemove4_t)(gx::At(0x563320)))(m, v0[ii]); } else if (mode == 10) { BYTE** v0 = *(BYTE***)(m + 0x2b0); BYTE** v1 = *(BYTE***)(m + 0x2b8); int ii = idx - k; if (v0 && ii >= 0 && v0 + ii < v1) ((PieceRemove3_t)(gx::At(0x569980)))(m, v0[ii], 0, 0, 0); } else if (mode == 9) ((PieceRemove2_t)(gx::At(0x563b40)))(m, idx - k, true, 0); else ((PieceRemove_t)(gx::At(0x56abb0)))(m, idx - k, mode, 0); } return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static void PieceTestTick() {
    std::wstring fn = GameDir() + L"DistrictPlanner.piecetest"; FILE* f = _wfopen(fn.c_str(), L"r"); if (!f) return;
    int off = 0xf840, idx = 0, mode = 3, cnt = 1; fscanf(f, "%x %d %d %d", &off, &idx, &mode, &cnt); fclose(f); DeleteFileW(fn.c_str());
    BYTE* m = *(BYTE**)(gx::Game() + off); if (!m) { Log("piecetest: no manager at +0x%x", off); return; }
    int n0 = PieceCount(m); bool ok = PieceRemoveSafe(m, idx, mode, cnt);
    Log("piecetest mgr +0x%x idx %d mode %d x%d: pieces %d -> %d %s", off, idx, mode, cnt, n0, PieceCount(m), ok ? "" : "CRASH caught");
}
// test: DistrictPlanner.destroyline "tool mgrOffset x1 z1 x2 z2" - the game's line tool (road_destroy, rail_destroy, ...) over a stretch, as LineRemove does
static void DestroyLineTick() {
    std::wstring fn = GameDir() + L"DistrictPlanner.destroyline"; FILE* f = _wfopen(fn.c_str(), L"r"); if (!f) return;
    char tn[64] = {}; int mg = 0xf7a0; float x1 = 0, z1 = 0, x2 = 0, z2 = 0; fscanf(f, "%63s %x %f %f %f %f", tn, &mg, &x1, &z1, &x2, &z2); fclose(f); DeleteFileW(fn.c_str());
    int r = gx::LineRemove(mg, V3{ x1, 0, z1 }, V3{ x2, 0, z2 }, tn); Log("destroyline %s mgr 0x%x: result %d", tn, mg, r);
}
static void TraceUpdTick() {
    std::wstring fn = GameDir() + L"DistrictPlanner.traceupd"; FILE* f = _wfopen(fn.c_str(), L"r"); if (!f) return;
    char nm[48] = "x"; int mo = 0xf7a0; float x = 0, z = 0; fscanf(f, "%47s %x %f %f", nm, &mo, &x, &z); fclose(f); DeleteFileW(fn.c_str());
    gx::TraceUpdTest(nm, mo, V3{ x, 0, z });
}
#include "traffic_game.inl"
static void GameThreadTick() {
    if (DeleteFileW((GameDir() + L"DistrictPlanner.piecewatch").c_str())) PieceWatchArm();
    PieceTestTick(); gx::TraceTick(); DestroyLineTick(); TraceUpdTick();
    if (!gx::Supported()) return;
    GuiDiffTick();
    { std::wstring fa = GameDir() + L"DistrictPlanner.chainarm"; if (DeleteFileW(fa.c_str())) { gx::InstallChainHooks(); InterlockedExchange(&gx::g_chainN, 0); InterlockedExchange(&gx::g_chainArm, 1); Log("chain log armed"); } }
    BldDumpTick(); PieceDumpTick(); trf::Tick();
    {   std::wstring fn = GameDir() + L"DistrictPlanner.destroytest";      // test: "x z" - the buildings within 6 m are removed at once
        FILE* f = _wfopen(fn.c_str(), L"r");
        if (f) { float x = 0, z = 0, ft = 1e-5f; int fl = 0; fscanf(f, "%f %f %d %f", &x, &z, &fl, &ft); fclose(f); DeleteFileW(fn.c_str());
            int n = gx::NearBuildings(V3{ x, 0, z }, 6.0f);
            for (int q = 0; q < n; ++q) { BYTE* bl = gx::g_near[q]; const char* nm = *(const char**)(bl + 0x318);
                bool ok = true;
                if (fl == 2) { ok = gx::DemolishRaw(bl); Log("destroytest '%s': demolish %s", nm ? nm : "?", ok ? "called" : "CRASH"); bool pq = gx::ProcessQueueRaw(); Log("destroytest: process queue %s, building in list now: %d", pq ? "ok" : "CRASH", (int)(gx::NearBuildings(V3{ x, 0, z }, 6.0f))); }
                else if (fl == 3) { bool pq = gx::ProcessQueueRaw(); Log("destroytest: process queue %s, near %d", pq ? "ok" : "CRASH", (int)(gx::NearBuildings(V3{ x, 0, z }, 6.0f))); }
                else { ok = gx::DestroyRaw(bl, fl != 0, ft); Log("destroytest '%s' at %.0f %.0f: %s", nm ? nm : "?", x, z, ok ? "called" : "CRASH caught"); } } } }
    if (DeleteFileW((GameDir() + L"DistrictPlanner.treetools").c_str())) { std::vector<std::pair<std::string, std::vector<std::string>>> t; TreeTools(t, true); }
    StageDumpTick();
    ResDumpTick();
    if (g_dumpTools.exchange(false)) gx::DumpTools();
    if (g_dumpLoad.exchange(false)) DumpLoadNow();
    if (g_dumpRoads.exchange(false)) DumpRoadsNow();
    if (g_camMove.exchange(false)) CamMoveNow();
    {   // RE: DistrictPlanner.snap1 / snap2 - memory of G before / after a change (e.g. the pause key); the words that differ are logged
        static std::vector<BYTE> snap; const int N = 0x14000;
        std::wstring f1 = GameDir() + L"DistrictPlanner.snap1", f2 = GameDir() + L"DistrictPlanner.snap2";
        if (GetFileAttributesW(f1.c_str()) != INVALID_FILE_ATTRIBUTES && DeleteFileW(f1.c_str())) { snap.assign(N, 0); for (int o = 0; o < N; o += 0x100) ReadMem(gx::Game() + o, &snap[o], 0x100); Log("snap1 taken"); }
        if (GetFileAttributesW(f2.c_str()) != INVALID_FILE_ATTRIBUTES && DeleteFileW(f2.c_str()) && !snap.empty()) {
            std::vector<BYTE> now(N, 0); for (int o = 0; o < N; o += 0x100) ReadMem(gx::Game() + o, &now[o], 0x100);
            int n = 0; for (int o = 0; o < N && n < 1500; o += 4) if (*(int*)&snap[o] != *(int*)&now[o]) { Log("snap diff G+0x%x: %d (%g) -> %d (%g)", o, *(int*)&snap[o], *(float*)&snap[o], *(int*)&now[o], *(float*)&now[o]); ++n; }
            Log("snap2: %d differing words", n);
        }
    }
    PendingCrossTick();
    if (g_dbgToolSet.exchange(false)) {
        void* tool = nullptr; const char* nm = g_dbgTool[0] ? gx::FindTool(g_dbgTool, &tool) : "(none)";
        if (nm) *(void**)(gx::Game() + gx::F(0xd428)) = tool;        // an empty name: no tool (the demolition brush off)
        Log("debug: current tool set to '%s' -> %p", g_dbgTool, tool);
    }
    if (!g_instBusy) return;
    for (int k = 0, lim = 12; k < lim; ++k) {
        InstantJob j; size_t at;
        { std::lock_guard<std::mutex> l(g_instMx); if (g_instAt >= g_inst.size() && !g_instRetried) {
                g_instRetried = true; g_inst.resize(g_instN);
                // route pieces refused while their neighbours were not standing yet are tried once more, in order
                // (probes after the build took 2 of 4 refused parallel pieces, replay 2026-12-01)
                for (size_t i = 0; i < g_instN; ++i) {
                    const InstantJob& o = g_inst[i];
                    if (!o.retry || g_instRes[i] == 1) continue;
                    // two refused pieces in a row: one straight piece from the joint before them to the joint after
                    // them instead (a 17 m arc and the piece after it on the parallel line, replay 2026-12-01)
                    if (i + 1 < g_instN && g_inst[i + 1].retry && g_instRes[i + 1] != 1 && o.kind == 1 && g_inst[i + 1].kind == 1 && o.type == g_inst[i + 1].type
                        && hypotf(o.b.x - g_inst[i + 1].a.x, o.b.z - g_inst[i + 1].a.z) < 0.5f && hypotf(g_inst[i + 1].b.x - o.a.x, g_inst[i + 1].b.z - o.a.z) < 90
                        // (one arc for two arcs; a straight one only for a slight bend - no corners, user 2026-12-13)
                        && ((o.curve && g_inst[i + 1].curve) || fabsf(remainderf(atan2f(g_inst[i + 1].b.z - g_inst[i + 1].a.z, g_inst[i + 1].b.x - g_inst[i + 1].a.x) - atan2f(o.b.z - o.a.z, o.b.x - o.a.x), 6.2831853f)) < 0.02f)) {
                        InstantJob m = o; m.b = g_inst[i + 1].b; m.hb = g_inst[i + 1].hb; m.curve = o.curve && g_inst[i + 1].curve; m.noSnap = (o.noSnap & 1) | (g_inst[i + 1].noSnap & 2);
                        g_inst.push_back(m); g_instOrig.push_back(i);
                        Log("instant build: refused pieces %.0f %.0f -> %.0f %.0f -> %.0f %.0f tried again as one piece", o.a.x, o.a.z, o.b.x, o.b.z, m.b.x, m.b.z);
                        ++i; continue;
                    }
                    g_inst.push_back(o); g_instOrig.push_back(i);

                }
                for (size_t i = g_instN; i-- > 0;) {
                    const InstantJob& o = g_inst[i];
                    if (true) continue;   // retry from the far end switched off: roads / wires became rings, footpaths ran into junctions (user screenshots v0.54)   // footpaths only: a road / wire drawn from a loose end came out as a ring (user screenshot v0.54)
                    InstantJob rj = o; std::swap(rj.a, rj.b); std::swap(rj.ha, rj.hb); if (rj.chain >= 0) rj.chain += 1000000;   // wires / pipes too: drawn from the consumer end
                    g_inst.push_back(rj); g_instOrig.push_back(i);
                }
                Log("instant build: retrying %zu refused street / footpath pieces from the far end", g_instOrig.size());
            }
            if (g_instAt >= g_inst.size()) { int ow = ApplyOneWays(g_inst); if (ow) Log("instant build: %d road pieces made one-way", ow);
                g_instBusy = false; Log("instant build: done (%d probes so far, game %.2f GB)", gx::g_probeCount, GameMemGB()); return; } at = g_instAt++; j = g_inst[at]; }
        if (j.kind == 16) lim = 300; else if (j.kind == 15) lim = 100;      // demolition calls: the game checks its limit for houses with people (homeless) from counts that update a frame later, so a burst of calls in a frame gets through (a trickle of 8 per frame did 1 house per 20 s)
        if (at % 200 == 0 || (j.kind >= 3 && at % 10 == 0)) {   // memory of the game while the build goes on (user, 2026-11-30: a big district froze the PC)
            PROCESS_MEMORY_COUNTERS_EX pm{}; pm.cb = sizeof(pm);
            GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pm, sizeof(pm));
            MEMORYSTATUSEX ms{}; ms.dwLength = sizeof(ms); GlobalMemoryStatusEx(&ms);
            Log("instant build: job %zu of %zu (kind %d), game %.2f GB, free RAM %.2f GB", at, g_inst.size(), j.kind, pm.PrivateUsage / 1073741824.0, ms.ullAvailPhys / 1073741824.0);
        }
        int code;
        if (j.kind == 18) {     // plan check: would the game take this piece on the ground as it is now (probe, nothing built)
            V3 A = j.a, B = j.b; A.y = TerrainHeight(A.x, A.z) + j.ha; B.y = TerrainHeight(B.x, B.z) + j.hb;
            gx::g_noSnapA = (j.noSnap & 1) != 0; gx::g_noSnapB = (j.noSnap & 2) != 0; gx::g_curveNow = false;
            const bool ok = gx::LineProbe(j.mgr ? j.mgr : 0xf7a0, j.lineType, j.sub, -20, j.type.c_str(), A, B);
            gx::g_noSnapA = gx::g_noSnapB = false;
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = ok ? 1 : 0; }
            continue;
        }
        if (j.kind == 17) {     // RE: which variants of the asphalt road piece j.a -> j.b would the game take (probes only)
            auto pr = [&](V3 p, V3 q) { p.y = TerrainHeight(p.x, p.z); q.y = TerrainHeight(q.x, q.z);
                return (j.mgr == 0xf968 ? gx::LineProbe(0xf968, 0, 0, -20, "pedestrianway", p, q) : gx::LineProbe(0xf7a0, 1, 0, -20, "road_asphalt", p, q)) ? '1' : '0'; };
            gx::g_noSnapA = j.sub == 1 || j.sub == 3; gx::g_noSnapB = j.sub == 1 || j.sub == 2;   // sub: 0 both snapped, 1 none, 2 start only, 3 end only
            V3 A = j.a, B = j.b; float dx = B.x - A.x, dz = B.z - A.z, L = std::max(0.01f, hypotf(dx, dz)), ux = dx / L, uz = dz / L, nx = -uz, nz = ux;
            std::string r; r += pr(A, B); r += ' '; r += pr(B, A); r += " side";
            for (float o : { -8.0f, -6.0f, -4.0f, -2.0f, 2.0f, 4.0f, 6.0f, 8.0f, 12.0f }) { r += ' '; r += pr({ A.x + nx * o, 0, A.z + nz * o }, { B.x + nx * o, 0, B.z + nz * o }); }
            r += " short"; for (float c : { 5.0f, 10.0f, 15.0f }) { r += ' '; r += pr({ A.x + ux * c, 0, A.z + uz * c }, { B.x - ux * c, 0, B.z - uz * c }); }
            r += " halves "; V3 M{ (A.x + B.x) / 2, 0, (A.z + B.z) / 2 }; r += pr(A, M); r += pr(M, B);
            r += " endmoved"; for (float c : { -10.0f, 10.0f }) { r += ' '; r += pr(A, { B.x + nx * c, 0, B.z + nz * c }); r += pr({ A.x + nx * c, 0, A.z + nz * c }, B); }
            gx::g_noSnapA = gx::g_noSnapB = gx::g_noHalves = false;
            Log("rprobe%s %.0f %.0f -> %.0f %.0f: as is / reversed %s (side -8..12 left of a->b; shortened 5/10/15 at both ends; halves; end b / a moved -10, +10 sideways)", j.mgr == 0xf968 ? " footpath" : j.sub == 1 ? " nosnap" : j.sub == 2 ? " snapA" : j.sub == 3 ? " snapB" : "", A.x, A.z, B.x, B.z, r.c_str());
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = 1; }
            continue;
        }
        if (j.kind == 14) {     // network report of the square j.a +- j.ha into DistrictPlanner.report.txt (and a summary in the log)
            NetReport(j.a, j.ha > 0 ? j.ha : 300);
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = 1; }
            continue;
        }
        if (j.kind == 16) {     // the area demolition brush at j.a on the line manager j.mgr
            code = gx::DemolishBrush(j.mgr, j.a);
            { static int nl = 0; if (nl++ < 60) Log("demolish brush mgr 0x%x at %.0f %.0f: %s", j.mgr, j.a.x, j.a.z, code == 1 ? "committed" : code == 0 ? "nothing there" : "failed"); }
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = code; }
            continue;
        }
        if (j.kind == 15) {     // demolish the building standing at j.a (named j.type when given): the game's own call
            // behind the script command Building_Demolish (11012): exe 0x181190(G, building, 1, 1, 0, 0, 0), build 26898154
            code = 0;
            const gx::GameBuild* gb = gx::Build();
            if (gx::NewBuild()) {
                int n = gx::NearBuildings(j.a, 3.0f);
                if (j.ptr) {      // the building itself (taken from the zone scan of this frame's list): no matching by place and name
                    BYTE** v = *(BYTE***)(gx::Game() + gx::F(0x11b08)); BYTE** e = *(BYTE***)(gx::Game() + gx::F(0x11b10)); bool inList = false;
                    for (BYTE** it = v; it && it < e; ++it) if ((uintptr_t)*it == j.ptr) { inList = true; break; }
                    if (inList) { BYTE* bl = (BYTE*)j.ptr; eng::KillResidents(j.ptr); code = gx::DemolishRaw(bl) ? 1 : -2; if (code != 1) Log("demolish %p: CRASH caught", bl); else eng::FinishDemolition(j.ptr); }
                    else code = 1;    // already gone
                    n = 0;
                }
                for (int q = 0; q < n && code == 0 && !j.ptr; ++q) {
                    BYTE* bl = gx::g_near[q]; const char* nm = *(const char**)(bl + 0x318);
                    if (!j.type.empty() && (!nm || (j.type != nm && std::string("MIRRORZ_") + j.type != nm))) continue;
                    code = gx::DemolishRaw(bl) ? 1 : -2;
                    Log("demolish '%s' at %.0f %.0f: %s", nm ? nm : "?", j.a.x, j.a.z, code == 1 ? "done" : "CRASH caught");
                }
                if (code == 0 && !j.ptr) Log("demolish at %.0f %.0f: no building '%s' there", j.a.x, j.a.z, j.type.c_str());
            } else Log("demolish: not supported in this game build");
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = code; }
            continue;
        }
        if (j.kind == 13) {     // debug: the connection records of the building standing at j.a (0x30 bytes from +0xa10)
            int n = gx::NearBuildings(j.a, 6.0f); code = 0;
            for (int q = 0; q < n && q < 3; ++q) {
                BYTE* bl = gx::g_near[q]; const char* nm = *(const char**)(bl + 0x318);
                BYTE* c0 = *(BYTE**)(bl + 0xa10); BYTE* c1 = *(BYTE**)(bl + 0xa18);
                Log("CONN '%s' at %p: %d records", nm ? nm : "?", bl, (int)((c1 - c0) / gx::CS()));
                for (BYTE* c = c0; c && c < c1; c += gx::CS()) {
                    const int* ii = (const int*)c; const float* f = (const float*)(c + 8);
                    Log("CONN   kind %d (+4 %d) pos %.2f %.2f %.2f | %.2f %.2f %.2f | +0x20 %d +0x28 %p", ii[0], ii[1], f[0], f[1], f[2], f[3], f[4], f[5], *(int*)(c + 0x20), *(void**)(c + 0x28));
                }
                code = 1;
            }
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = code; }
            continue;
        }
        if (j.kind == 12) {     // conveyor from the output port j.a (height j.ha) to the input port j.b (height j.hb)
            V3 a{ j.a.x, TerrainHeight(j.a.x, j.a.z) + j.ha, j.a.z }, b{ j.b.x, TerrainHeight(j.b.x, j.b.z) + j.hb, j.b.z };
            // the preview validity byte (mgr+0x315) stays 0 for conveyors even on free ground: no probe, the commit decides
            bool pr = true;
            code = gx::LineRaw(0xf800, 10, 0, -20, "conveyor", a, b);
            if (code != 1 && !pr) {                       // reversed (the game may want the line drawn from the input)
                bool pr2 = gx::LineProbe(0xf800, 10, 0, -20, "conveyor", b, a);
                if (pr2) code = gx::LineRaw(0xf800, 10, 0, -20, "conveyor", b, a);
                Log("conveyor %.0f %.0f (h %.1f) -> %.0f %.0f (h %.1f), %.0f m: forward refused by the probe, reversed %s", a.x, a.z, j.ha, b.x, b.z, j.hb, hypotf(b.x - a.x, b.z - a.z), !pr2 ? "refused too" : code == 1 ? "BUILT" : "passed the probe, refused on commit");
            } else Log("conveyor %.0f %.0f -> %.0f %.0f, %.0f m: %s", a.x, a.z, b.x, b.z, hypotf(b.x - a.x, b.z - a.z), code == 1 ? "BUILT" : "passed the probe, refused on commit");
            {   static int exp = 0;                           // experiments on the first refusals: what does the game take at all?
                if (code != 1 && exp++ < 2) {
                    float dx = b.x - a.x, dz = b.z - a.z, L = hypotf(dx, dz); dx /= L; dz /= L;
                    auto P = [&](V3 p, V3 q) { return (int)gx::LineProbe(0xf800, 10, 0, -20, "conveyor", p, q); };
                    float tg = TerrainHeight(a.x, a.z);
                    V3 o15{ a.x + dx * 15, 0, a.z + dz * 15 };
                    int r1 = P(a, { o15.x, a.y, o15.z }), r2 = P(a, { o15.x, tg + 6, o15.z }), r3 = P(a, { o15.x, tg, o15.z });
                    int r4 = P({ a.x, tg, a.z }, { o15.x, tg, o15.z });
                    V3 f1{ a.x + 60, 0, a.z + 60 }, f2{ a.x + 80, 0, a.z + 60 };
                    int r5 = P({ f1.x, TerrainHeight(f1.x, f1.z) + 3, f1.z }, { f2.x, TerrainHeight(f2.x, f2.z) + 3, f2.z });
                    int r6 = P({ b.x - dx * 15, b.y, b.z - dz * 15 }, b), r7 = P({ b.x - dx * 15, TerrainHeight(b.x, b.z) + 3, b.z - dz * 15 }, b);
                    Log("CONVEYOR EXP: port->15 m level %d, ->15 m at 6 m %d, ->15 m ground %d, ground at port %d, free 20 m piece %d, 15 m -> input level %d, 15 m low -> input %d", r1, r2, r3, r4, r5, r6, r7);
                }
            }
            diag::Count("build.conveyor", code == 1);
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = code; }
            continue;
        }
        if (j.kind == 21) {     // a pipe stretch j.a -> j.b by the game's cancel tools (water / sewage; the brush skips pipes)
            code = 0; for (const char* tn : { "pipe_cancel", "waterpipe_cancel", "sewagepipe_cancel" }) { code = gx::LineRemove(j.mgr ? j.mgr : 0xfaf0, j.a, j.b, tn); if (code == 1) break; }
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = code; }
            continue;
        }
        if (j.kind == 10) {     // debug: remove a footpath stretch j.a -> j.b
            code = gx::LineRemove(0xf968, j.a, j.b);
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = code; }
            continue;
        }
        if (j.kind == 9) {      // debug: probe one road piece j.a -> j.b (nothing built)
            code = gx::LineProbe(0xf7a0, 1, 0, -20, "road_asphalt", j.a, j.b) ? 1 : 0;
            Log("XPROBE road %.1f %.1f -> %.1f %.1f: %s", j.a.x, j.a.z, j.b.x, j.b.z, code ? "accepted" : "refused");
            if (!code) {
                V3 m{ (j.a.x + j.b.x) / 2, 0, (j.a.z + j.b.z) / 2 }; std::string what;
                for (int mo : { 0xf7a0, 0xf7a8, 0xf800, 0xf858, 0xf8b0, 0xf908, 0xf968, 0xf9c0, 0xfa18, 0xfa20, 0xfa98, 0xfaf0 }) {
                    std::vector<std::vector<V3>> M; ListNetLines(mo, M); float best = 1e9f;
                    for (auto& l : M) for (size_t k = 0; k + 1 < l.size(); ++k) {
                        float dx = l[k + 1].x - l[k].x, dz = l[k + 1].z - l[k].z, l2 = dx * dx + dz * dz;
                        for (int q = 0; q <= 4; ++q) { V3 pp{ j.a.x + (j.b.x - j.a.x) * q / 4, 0, j.a.z + (j.b.z - j.a.z) * q / 4 };
                            float t = l2 > 0 ? std::clamp(((pp.x - l[k].x) * dx + (pp.z - l[k].z) * dz) / l2, 0.0f, 1.0f) : 0;
                            best = std::min(best, hypotf(l[k].x + dx * t - pp.x, l[k].z + dz * t - pp.z)); }
                    }
                    if (best < 20) { char b[48]; snprintf(b, sizeof(b), " mgr+0x%x %.1fm", mo, best); what += b; }
                    if (best < 20) {   // the nearest piece of this network, whole
                        float bd2 = 1e9f; const std::vector<V3>* bl = nullptr;
                        for (auto& l : M) for (auto& p2 : l) { float d2 = hypotf(p2.x - m.x, p2.z - m.z); if (d2 < bd2) { bd2 = d2; bl = &l; } }
                        if (bl) { std::string pts2; char b2[40]; for (size_t k = 0; k < bl->size(); k += std::max<size_t>(1, bl->size() / 6)) { snprintf(b2, sizeof(b2), " (%.0f %.0f %.1f)", (*bl)[k].x, (*bl)[k].z, (*bl)[k].y); pts2 += b2; }
                            snprintf(b2, sizeof(b2), " (%.0f %.0f %.1f)", bl->back().x, bl->back().z, bl->back().y); pts2 += b2;
                            Log("XPROBE: mgr+0x%x nearest piece (%zu pts, %zu pieces in the network):%s", mo, bl->size(), M.size(), pts2.c_str()); }
                    }
                }
                std::string occ; for (int q = 0; q <= 10; ++q) occ += (char)('0' + Occupied(j.a.x + (j.b.x - j.a.x) * q / 10, j.a.z + (j.b.z - j.a.z) * q / 10));
                Log("XPROBE: lines within 20 m:%s | occupied along %s | heights %.1f %.1f %.1f", what.empty() ? " none" : what.c_str(), occ.c_str(), TerrainHeight(j.a.x, j.a.z), TerrainHeight(m.x, m.z), TerrainHeight(j.b.x, j.b.z));
            }
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = code; }
            continue;
        }
        if (j.kind == 8) {      // experiment: how a road may meet a footpath (probes only, nothing is built)
            const char* tn = "road_asphalt"; int done = 0;
            for (int mo : { 0xf968, 0xf7a8 }) {
                std::vector<std::vector<V3>> M; ListNetLines(mo, M);
                std::vector<std::pair<float, size_t>> c;
                for (size_t i = 0; i < M.size(); ++i) if (M[i].size() >= 2) {
                    float len = hypotf(M[i].back().x - M[i].front().x, M[i].back().z - M[i].front().z);
                    if (len >= 15) c.push_back({ hypotf((M[i].front().x + M[i].back().x) / 2 - j.a.x, (M[i].front().z + M[i].back().z) / 2 - j.a.z), i });
                }
                std::sort(c.begin(), c.end());
                for (size_t k = 0; k < c.size() && k < 4; ++k) {
                    auto& l = M[c[k].second];
                    float len = hypotf(l.back().x - l.front().x, l.back().z - l.front().z);
                    V3 d{ (l.back().x - l.front().x) / len, 0, (l.back().z - l.front().z) / len }, n{ -d.z, 0, d.x };
                    V3 Mi{ (l.front().x + l.back().x) / 2, 0, (l.front().z + l.back().z) / 2 }, N = l.front();
                    auto P = [&](V3 p, V3 q) { return (int)gx::LineProbe(0xf7a0, 1, 0, -20, tn, p, q); };
                    auto off = [&](V3 p, float s2, float t2) { return V3{ p.x + n.x * s2 + d.x * t2, 0, p.z + n.z * s2 + d.z * t2 }; };
                    int A = P(off(Mi, -15, 0), off(Mi, 15, 0)), B = P(off(Mi, -15, 0), Mi), C = P(off(N, -15, 0), off(N, 15, 0)), D = P(off(N, -15, 0), N);
                    int E = P(off(Mi, -12, -10), off(Mi, -12, 10)), F = P(off(Mi, -15, 0), off(Mi, -3, 0));
                    Log("XTEST footpath mgr+0x%x piece %.0f m at %.0f %.0f: cross middle %d, end on middle %d, cross node %d, end on node %d, parallel 12 m off %d, end 3 m short %d",
                        mo, len, Mi.x, Mi.z, A, B, C, D, E, F);
                    ++done;
                }
            }
            Log("XTEST done (%d footpath pieces near %.0f %.0f)", done, j.a.x, j.a.z);
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = 1; }
            continue;
        }
        if (j.kind == 7) {      // access street from the loose street end at j.a to a game road
            static int doneGroup = -1;           // one access per group (j.chain): the other zone ends are skipped once one is built
            if (j.chain >= 0 && j.chain == doneGroup) { code = 1; Log("access street from %.0f %.0f: skipped, the zone already has one", j.a.x, j.a.z); }
            else { code = AccessRoad(j.a, j.b, j.lineType); if (code == 1 || code == 2) doneGroup = j.chain; }
            diag::Count("build.access", code == 1);
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = code; }
            continue;
        }
        if (j.kind == 22) {     // rail signal at j.a: chain when j.arg, one way towards j.b (a direction; zero: both ways)
            const int rc = gx::SignalRaw(j.a.x, j.a.z, j.b.x, j.b.z, j.arg == 1);
            if (rc) Log("signal at %.0f %.0f not placed: %s", j.a.x, j.a.z, rc == 1 ? "no track there" : "refused");
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = rc ? 0 : 1; }
            continue;
        }
        if (j.kind == 6) {      // tree of type j.type at j.a: planted by the render thread (h_ForestRefresh)
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = 0; }
            { std::lock_guard<std::mutex> l(g_treeMx); g_treeQ.push_back({ j.type, j.a, at }); }
            continue;
        }
        if (j.kind == 19) {     // footpath entrance check / repair for the building standing at j.a (j.lineType path kind)
            code = PedRepair(j.a, j.lineType, j.sub) ? 1 : 0;
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = code; }
            continue;
        }
        if (j.kind == 5) {      // driveway check / repair for the building standing at j.a
            code = RoadRepair(j.a, j.lineType) ? 1 : 0;
            diag::Count("build.driveway", code == 1);
            { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = code; }
            continue;
        }
        static int deadChain = -1;
        if (j.chain >= 0 && j.chain == deadChain) {
            // an earlier piece of this wire / pipe was refused: building the rest gave wires from nowhere to nowhere
            Log("instant build: utility piece %.0f %.0f -> %.0f %.0f skipped, the line is broken before it", j.a.x, j.a.z, j.b.x, j.b.z);
            std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = 0;
            continue;
        }
        if (j.kind == 0) {
            void* tool = nullptr;
            const char* nm = gx::FindTool(j.type.c_str(), &tool);
            code = -100;
            if (nm) {
                V3 p{ j.a.x, TerrainHeight(j.a.x, j.a.z), j.a.z };
                int step = (o_RotStep && g_bld) ? o_RotStep(g_bld, j.rot + 6.2831853f / 256.0f) : 0;
                code = gx::PlaceRaw(nm, tool, p, j.rot, step, j.mirror);
                // streets go first now (user, 2026-11-30: "stops, roads, buildings, driveways, footpaths"): a building
                // the game refuses because a road is in the way (code 1) is moved away from the nearest built road
                // a moved building may then stand in its neighbour's way (code 4, in-game A/B 2026-11-30): the
                // neighbour within 40 m of a moved one is moved the same way
                static std::vector<V3> s_moved;
                bool nearMoved = false; for (auto& q : s_moved) if (hypotf(q.x - p.x, q.z - p.z) < 40) nearMoved = true;
                if (j.shift && (code == 1 || (code == 4 && nearMoved))) {
                    std::vector<std::vector<V3>> L; ListNetLines(0xf7a0, L);
                    float bd = 1e9f; V3 nr{};
                    for (auto& l : L) for (size_t q = 0; q + 1 < l.size(); ++q) {
                        float dx = l[q + 1].x - l[q].x, dz = l[q + 1].z - l[q].z, l2 = dx * dx + dz * dz;
                        float t = l2 > 1e-4f ? std::clamp(((p.x - l[q].x) * dx + (p.z - l[q].z) * dz) / l2, 0.0f, 1.0f) : 0;
                        V3 c{ l[q].x + dx * t, 0, l[q].z + dz * t }; float d = hypotf(c.x - p.x, c.z - p.z);
                        if (d < bd) { bd = d; nr = c; }
                    }
                    if (bd < 80 && bd > 0.01f) for (float sh : { 2.0f, 4.0f, 6.0f }) {
                        V3 q{ p.x + (p.x - nr.x) / bd * sh, 0, p.z + (p.z - nr.z) / bd * sh }; q.y = TerrainHeight(q.x, q.z);
                        code = gx::PlaceRaw(nm, tool, q, j.rot, step, j.mirror);
                        Log("instant build: '%s' refused (road or moved neighbour) at %.0f %.0f, moved %.0f m from the road: %s (code %d)", j.type.c_str(), p.x, p.z, sh, code == -1 ? "placed" : "refused", code);
                        diag::Count("build.building.shift", code == -1);
                        if (code == -1) { s_moved.push_back(p); if (s_moved.size() > 64) s_moved.erase(s_moved.begin()); }
                        if (code != 1 && code != 4) break;
                    }
                }
            }
            diag::Count("build.building", code == -1);
            if (code == -300) diag::Fail("build.building.fault", "'%s' at %.0f %.0f", j.type.c_str(), j.a.x, j.a.z);
            else if (code == -100) diag::Fail("build.building.notool", "no tool '%s'", j.type.c_str());
            if (code != -1) Log("instant build: '%s' at %.0f %.0f -> %s (code %d)", j.type.c_str(), j.a.x, j.a.z,
                                code == -100 ? "no such build tool" : code == -300 ? "CRASH caught" : "refused by the game", code);
            k += 3;         // a building is heavier than a line
        } else {
            // ends at a building sit at its connection point's height (wires on poles 5-7 m up, pipes 2-4 m down)
            V3 a{ j.a.x, j.absH ? j.ha : TerrainHeight(j.a.x, j.a.z) + j.ha, j.a.z }, b{ j.b.x, j.absH ? j.hb : TerrainHeight(j.b.x, j.b.z) + j.hb, j.b.z };
            if (j.kind == 1 && j.mgr == 0xf908) {
                // a track end within 3 m of a loose rail end goes onto it: the arc before ended 1-2 m off its planned
                // point and the next piece, started at that point, left the line broken (in game 2026-12-07)
                std::vector<NetPiece> P; std::vector<NetNode> N; ListNetPieces(0xf908, P, N);
                for (V3* e : { &a, &b }) {
                    float best = 3.0f; const NetNode* to = nullptr;
                    for (auto& n : N) { const float d = hypotf(n.p.x - e->x, n.p.z - e->z); if (n.deg == 1 && d < best) { best = d; to = &n; } }
                    if (to && best > 0.05f) { e->x = to->p.x; e->z = to->p.z; }
                }
            }
            if (j.kind == 1 && j.mgr == 0xf908 && j.lineType == 20 && j.absH && j.retry) {
                // a tunnel's mouths as shallow as the game takes them (user 2026-12-15: portals without a 3D model - the box is drawn only where the mouth stands at the ground).
                // The game refuses mouths with 0.7-3.3 m of ground over them (1120) but takes some at the ground: ask it, shallowest pair first
                const float gA = TerrainHeight(a.x, a.z), gB = TerrainHeight(b.x, b.z);
                std::vector<float> ca{ 0.0f, 0.4f, 3.6f, 5.0f }, cb{ 0.0f, 0.4f, 3.6f, 5.0f };
                // (a mouth is lifted by 4 m at most: the pieces beside it were planned for the old height and ramp to it over 60+ m; a 14 m lift left 10 m of step, 2026-12-15)
                const float pA = gA - a.y, pB = gB - b.y; if (pA > 0.5f && pA < 14) ca.push_back(pA); if (pB > 0.5f && pB < 14) cb.push_back(pB);
                ca.erase(std::remove_if(ca.begin(), ca.end(), [&](float c) { return c < pA - 4.0f; }), ca.end()); cb.erase(std::remove_if(cb.begin(), cb.end(), [&](float c) { return c < pB - 4.0f; }), cb.end());
                // (a tunnel with an end brought out to the ground is asked at the ground only: the game took such a tunnel only with one end ~4 m under it - an end without a box;
                // refused, the tunnel goes back to the plan's own ends, dug open in front of them, which the game takes 3-4 m under the original ground with the box showing - 2026-12-15)
                if (j.groundOnly) { ca.erase(std::remove_if(ca.begin(), ca.end(), [&](float c) { return c > 0.45f && c > pA + 0.5f; }), ca.end()); cb.erase(std::remove_if(cb.begin(), cb.end(), [&](float c) { return c > 0.45f && c > pB + 0.5f; }), cb.end()); }
                if (ca.empty()) ca.push_back(pA); if (cb.empty()) cb.push_back(pB);
                std::vector<std::pair<float, float>> pairs; for (float x : ca) for (float y : cb) pairs.push_back({ x, y });
                std::sort(pairs.begin(), pairs.end(), [](const std::pair<float, float>& p, const std::pair<float, float>& q) { return p.first + p.second < q.first + q.second; });
                int probes = 0; bool ok = false; V3 A = a, B = b;
                for (auto& pr : pairs) { if (probes >= 30) break; ++probes; A.y = gA - pr.first; B.y = gB - pr.second;
                    if (gx::LineProbe(0xf908, j.lineType, j.sub, -20, j.type.c_str(), A, B)) { ok = true; break; } }
                Log("tunnel %.0f %.0f -> %.0f %.0f: planned cover %.1f / %.1f m, %s after %d probes: cover %.1f / %.1f m", a.x, a.z, b.x, b.z, gA - a.y, gB - b.y, ok ? "the game takes" : "no pair taken", probes, gA - A.y, gB - B.y);
                if (ok) { a.y = A.y; b.y = B.y; j.ha = a.y; j.hb = b.y; std::lock_guard<std::mutex> l(g_instMx); if (at < g_instH.size()) g_instH[at] = { a.y, b.y }; }
            }
            if (j.kind == 2) {
                // a footpath ending on a road: onto the road's node if one stands within 2 m (in-game 2026-11-28: the
                // game moved the first link's end 0.9 m to its own node, the second link to the planned point was
                // refused - it would have left a 0.9 m road piece)
                std::vector<std::vector<V3>> roads; ListNetLines(0xf7a0, roads);
                for (V3* e : { &a, &b }) {
                    float bd = 2.0f; V3 best{};
                    for (auto& L : roads) if (L.size() >= 2) for (const V3* q : { &L.front(), &L.back() }) {
                        float d = hypotf(q->x - e->x, q->z - e->z);
                        if (d > 0.05f && d < bd) { bd = d; best = *q; }
                    }
                    if (bd < 2.0f) { Log("footpath end %.1f %.1f moved %.1f m onto the road node", e->x, e->z, bd); e->x = best.x; e->z = best.z; e->y = TerrainHeight(e->x, e->z) + (e == &a ? j.ha : j.hb); }
                }
            }
            // networks seen in the game's own calls: roads G+0xf7a0 (type -1 mud, 0 gravel, 1 asphalt, 2 asphalt with pavements), footpaths G+0xf968,
            // pipes G+0xfaf0 (type 20; sub 0/1 water small/big, 5/6 sewage), heating G+0xfa98 (type 10; sub 0 small, 1 big),
            // medium voltage G+0xfa20 and high voltage G+0xfa18 (type = start argument = 10 overhead, 20 underground); the start argument is -20 elsewhere
            const char* tn = j.kind == 1 ? (j.lineType < 0 ? "road_mud" : j.lineType == 0 ? "road_gravel" : j.lineType == 2 ? "road_asphaltside" : "road_asphalt")
                           : j.kind == 2 ? (j.lineType < 0 ? "pedestrianway_mud" : j.lineType == 0 ? "pedestrianway" : "pedestrianway_asplhalt")
                           : j.mgr == 0xfaf0 ? (j.sub >= 5 ? "sewagepipe_0" : "waterpipe_0") : j.mgr == 0xfa98 ? "heating_pipe_small" : j.lineType == 20 ? "eletric_ulow0" : "eletric_low0";
            if ((j.kind == 1 || j.kind == 3) && !j.type.empty()) tn = j.type.c_str();     // a piece with its own tool (bridges, decorative surfaces)
            // an arc continues the piece it starts on: when the piece before it in the queue was refused (or ended
            // elsewhere) there is none - the game took a stale direction and drew a ring (replay 2026-12-01); then it
            // is built straight
            {   static V3 lastB{}; static int lastCode = 0; static size_t lastAt = (size_t)-1;
                bool stands = false;       // a built piece ends at the arc's start: it continues that one (retries, user 2026-12-13)
                if (j.kind == 1 && j.curve && (lastAt + 1 != at || lastCode != 1 || hypotf(lastB.x - a.x, lastB.z - a.z) > 0.5f)) {
                    std::vector<NetPiece> P; std::vector<NetNode> N; ListNetPieces(j.mgr ? j.mgr : 0xf7a0, P, N);
                    for (auto& n : N) stands = stands || hypotf(n.p.x - a.x, n.p.z - a.z) < 0.5f; }
                if (j.kind == 1 && j.curve && !stands && (lastAt + 1 != at || lastCode != 1 || hypotf(lastB.x - a.x, lastB.z - a.z) > 0.5f)) {
                    if (j.retry) {          // a route's arc waits for the piece before it (a later round): never a chord (user 2026-12-13)
                        lastAt = at; lastCode = 0;
                        { std::lock_guard<std::mutex> l(g_instMx); if (at < g_instN) g_instRes[at] = 0; }
                        continue; }
                    j.curve = false; Log("arc piece %.0f %.0f -> %.0f %.0f: the piece before was not built - straight", a.x, a.z, b.x, b.z); }
                g_lastJobB = &lastB; g_lastJobCode = &lastCode; g_lastJobAt = &lastAt;
            }
            gx::g_curveNow = j.curve; gx::g_arcRNow = j.curve ? j.arcR : 0; gx::g_sdxNow = j.curve ? j.sdx : 0; gx::g_sdzNow = j.curve ? j.sdz : 0;
            gx::g_noSnapA = j.noSnap & 1; gx::g_noSnapB = (j.noSnap & 2) != 0; gx::g_noHalves = j.retry;
            if (j.kind == 3 && j.chain >= 0 && (j.mgr == 0xfa20 || j.mgr == 0xfa18) && j.lineType == 10) {
                // Overhead wire: built like a player does it (user, 2026-11-18). The whole chain from the plan is one
                // line port A -> port B; from the current pole the mod asks the game (preview validity mgr+0x315, no
                // building) whether a span to B is taken, else probes spots ahead (12-70 m, up to 90 degrees off the
                // direction) and stands the pole where the game accepts it and B is nearest / directly reachable.
                size_t e = at;
                { std::lock_guard<std::mutex> l(g_instMx); while (e + 1 < g_inst.size() && g_inst[e + 1].chain == j.chain) ++e; }
                V3 B; float hbB;
                { std::lock_guard<std::mutex> l(g_instMx); B = g_inst[e].b; hbB = g_inst[e].hb; }
                B.y = TerrainHeight(B.x, B.z) + hbB;
                V3 A0 = a, cur = a; int spans = 0, probes = 0; bool ok = false;
                // the suitable wire: the cheapest overhead variant that carries a substation's full load (2.5 MW)
                // (user: "use the proper wires, not any"); the game's own capacity function tells each variant
                {   static int pickSub = -2; static char pickName[32] = "eletric_low0";
                    if (pickSub == -2) {
                        pickSub = -1; float best = 1e9f, maxCap = -1; int maxSub = 0;
                        for (int v = 0; v < 4; ++v) {
                            float cap = gx::LineCapacity(10, v);
                            Log("wire: overhead variant %d (eletric_low%d) carries %.2f MW", v, v, cap);
                            if (cap >= 2.0f && cap < best) { best = cap; pickSub = v; }    // a substation is planned for 80 % of 2.5 MW
                            if (cap > maxCap) { maxCap = cap; maxSub = v; }
                        }
                        if (pickSub < 0) pickSub = maxSub;
                        snprintf(pickName, sizeof(pickName), "eletric_low%d", pickSub);
                        Log("wire: using %s", pickName);
                    }
                    if (j.mgr == 0xfa20) { j.sub = pickSub; tn = pickName; }
                }
                auto P = [&](V3 p, V3 q) { if (probes >= 600) return false; ++probes; return gx::LineProbe(j.mgr, j.lineType, j.sub, j.arg, tn, p, q); };   // at most 600 per wire / pipe (was up to 10 000)
                auto Build = [&](V3 p, V3 q) { return gx::LineRaw(j.mgr, j.lineType, j.sub, j.arg, tn, p, q) == 1; };
                // best-first search over pole spots with probes (nothing is built while searching); then the first span
                // of the found way is built and the search runs again from that pole (now a real one, so the game also
                // judges the bend there). Turns at a pole are kept within 75 degrees.
                // Planned like a player does it (user, 2026-11-18): any free port of the transformer, any free port of the
                // substation, poles along the streets, long straight spans, few poles. Candidate pole spots: both road sides
                // (7 m off the axis, every 12 m) and rings round the ports. Lazy A*: a span is asked of the game (probe)
                // only when the search takes it up; cost = length + 25 per pole + bend. Then the found line is built; if
                // a span is refused after all (bend at a real pole), the search runs again from the last standing pole.
                auto freePorts = [&](V3 p, std::vector<V3>& out) {
                    int n = gx::NearBuildings(p, 60.0f); BYTE* owner = nullptr;
                    for (int q = 0; q < n && !owner; ++q) {
                        BYTE* bl = gx::g_near[q]; BYTE* c0 = *(BYTE**)(bl + 0xa10); BYTE* c1 = *(BYTE**)(bl + 0xa18);
                        for (BYTE* c = c0; c && c < c1; c += gx::CS()) { V3 cp = *(V3*)(c + 8); if (*(int*)c == 8 && hypotf(cp.x - p.x, cp.z - p.z) < 4) { owner = bl; break; } }
                    }
                    if (!owner) { out.push_back(p); return; }
                    BYTE* c0 = *(BYTE**)(owner + 0xa10); BYTE* c1 = *(BYTE**)(owner + 0xa18);
                    for (BYTE* c = c0; c && c < c1; c += gx::CS()) if (*(int*)c == 8 && !*(void**)(c + 0x28)) { V3 cp = *(V3*)(c + 8); out.push_back(cp); }
                    if (out.empty()) out.push_back(p);
                };
                std::vector<V3> SA, SB; freePorts(a, SA); freePorts(B, SB);
                struct Nd { V3 p; int kind; };            // kind 0 start port, 1 goal port, 2 pole spot
                std::vector<Nd> nd;
                for (auto& q : SA) nd.push_back({ q, 0 });
                for (auto& q : SB) nd.push_back({ q, 1 });
                float x0 = std::min(a.x, B.x) - 150, x1 = std::max(a.x, B.x) + 150, z0 = std::min(a.z, B.z) - 150, z1 = std::max(a.z, B.z) + 150;
                {   std::vector<std::vector<V3>> roads; eng::ListNetLines(0xf7a0, roads);
                    for (auto& L : roads) for (size_t k = 0; k + 1 < L.size(); ++k) {
                        float dx = L[k + 1].x - L[k].x, dz = L[k + 1].z - L[k].z, len = hypotf(dx, dz); if (len < 1) continue;
                        float nx = -dz / len, nz = dx / len;
                        for (float t = 0; t <= len; t += 12) for (float off : { -13.0f, -9.0f, 9.0f, 13.0f }) {   // beyond the pavement, as the player stood them
                            V3 q{ L[k].x + dx * t / len + nx * off, 0, L[k].z + dz * t / len + nz * off };
                            if (q.x < x0 || q.x > x1 || q.z < z0 || q.z > z1) continue;
                            q.y = TerrainHeight(q.x, q.z); nd.push_back({ q, 2 });
                        }
                    }
                    {   std::lock_guard<std::mutex> l(g_instMx);           // the planner's route corners too
                        for (size_t q = at; q < e; ++q) { V3 w = g_inst[q].b; w.y = TerrainHeight(w.x, w.z); nd.push_back({ w, 2 }); } }
                    for (auto* S : { &SA, &SB }) for (auto& pp : *S) for (float rad : { 10.0f, 15.0f, 20.0f, 28.0f, 36.0f }) for (int k = 0; k < 24; ++k) {
                        float an = k * 0.2618f; V3 q{ pp.x + cosf(an) * rad, 0, pp.z + sinf(an) * rad }; q.y = TerrainHeight(q.x, q.z); nd.push_back({ q, 2 });
                    }
                }
                int validSpans = 0;
                // a pole within ~16 m of a port of the line's own start building is useless: anything started at it snaps
                // onto that port instead (in-game probe log v0.65) - such spots are dropped
                for (auto& n2 : nd) if (n2.kind == 2) for (auto& q : SA) if (hypotf(n2.p.x - q.x, n2.p.z - q.z) < 17) { n2.kind = 3; break; }
                {   // no pole in front of a building's road exit: it blocked the driveway (user screenshot v0.66)
                    V3 mid{ (a.x + B.x) / 2, 0, (a.z + B.z) / 2 };
                    int nb = gx::NearBuildings(mid, std::max(fabsf(a.x - B.x), fabsf(a.z - B.z)) / 2 + 160);
                    std::vector<V3> exits;
                    for (int q = 0; q < nb; ++q) { BYTE* bl = gx::g_near[q]; BYTE* c0 = *(BYTE**)(bl + 0xa10); BYTE* c1 = *(BYTE**)(bl + 0xa18);
                        for (BYTE* c = c0; c && c < c1; c += gx::CS()) if (*(int*)c == 0) exits.push_back(*(V3*)(c + 8)); }
                    int dropped = 0;
                    for (auto& n2 : nd) if (n2.kind == 2) for (auto& x : exits) if (hypotf(n2.p.x - x.x, n2.p.z - x.z) < 14) { n2.kind = 3; ++dropped; break; }
                    Log("wire: %zu road exits nearby, %d pole spots in front of them dropped", exits.size(), dropped);
                }
                auto search = [&](const std::vector<int>& starts, V3 startDir, std::vector<int>& path) {
                    // node state: best cost, parent, verified; open list (f, node, parent, cost, dir)
                    struct Op { float f; int n, par; float g; V3 dir; };
                    auto cmp = [](const Op& x, const Op& y) { return x.f > y.f; };
                    std::priority_queue<Op, std::vector<Op>, decltype(cmp)> open(cmp);
                    std::vector<int> par(nd.size(), -2); std::vector<char> closed(nd.size(), 0);
                    auto hB = [&](const V3& p) { float d = 1e9f; for (auto& q : SB) d = std::min(d, hypotf(q.x - p.x, q.z - p.z)); return d * 1.15f; };
                    for (int st : starts) open.push({ hB(nd[st].p), st, -1, 0, startDir });
                    int pops = 0; validSpans = 0;
                    std::vector<float> best(nd.size(), 1e9f);
                    while (!open.empty() && probes < 15000) {
                        Op o = open.top(); open.pop();
                        if (closed[o.n]) continue;
                        closed[o.n] = 1; par[o.n] = o.par; ++pops;
                        if (nd[o.n].kind == 1) { path.clear(); for (int x = o.n; x >= 0; x = par[x]) path.push_back(x); std::reverse(path.begin(), path.end()); return true; }
                        float dl = hypotf(o.dir.x, o.dir.z);
                        struct C { float f, g; int m; V3 dir; };
                        std::vector<C> cs;
                        for (size_t m = 0; m < nd.size(); ++m) {
                            if (closed[m] || nd[m].kind == 0 || nd[m].kind == 3 || (int)m == o.n) continue;
                            float dx = nd[m].p.x - nd[o.n].p.x, dz = nd[m].p.z - nd[o.n].p.z, L = hypotf(dx, dz);
                            if (L < 6 || L > 120) continue;
                            float cb = dl > 0.01f ? (dx * o.dir.x + dz * o.dir.z) / (L * dl) : 1.0f;
                            if (cb < (nd[m].kind == 1 ? 0.0f : 0.34f)) continue;          // bend over 70 degrees
                            if (nd[m].kind == 2) { bool crowd = false; for (auto& op : gx::g_wirePoles) if (hypotf(op.x - nd[m].p.x, op.z - nd[m].p.z) < 6) { crowd = true; break; } if (crowd) continue; }
                            float g = o.g + L + (nd[m].kind == 2 ? 25.0f : 0.0f) + (1.0f - cb) * 40.0f;
                            if (g >= best[m]) continue;
                            cs.push_back({ g + hB(nd[m].p), g, (int)m, { dx, 0, dz } });
                        }
                        // diversity: the best candidate of every 15-degree sector and length band (<=25, 50, 80, 120 m)
                        {   std::map<int, C> bucket;
                            for (auto& c : cs) {
                                float L = hypotf(c.dir.x, c.dir.z);
                                int sec = (int)floorf((atan2f(c.dir.z, c.dir.x) + 3.1416f) / 0.2618f), band = L <= 25 ? 0 : L <= 50 ? 1 : L <= 80 ? 2 : 3;
                                int key = sec * 4 + band;
                                auto it = bucket.find(key);
                                if (it == bucket.end() || c.f < it->second.f) bucket[key] = c;
                            }
                            cs.clear(); for (auto& kv : bucket) cs.push_back(kv.second);
                        }
                        std::sort(cs.begin(), cs.end(), [](const C& x, const C& y) { return x.f < y.f; });
                        for (size_t m = 0; m < nd.size(); ++m) if (nd[m].kind == 1 && !closed[m]) {   // a span into a goal port is always asked
                            float dx = nd[m].p.x - nd[o.n].p.x, dz = nd[m].p.z - nd[o.n].p.z, L = hypotf(dx, dz);
                            if (L < 6 || L > 60) continue;
                            if (dl > 0.01f && (dx * o.dir.x + dz * o.dir.z) / (L * dl) < 0.0f) continue;
                            float g = o.g + L;
                            cs.insert(cs.begin(), { g, g, (int)m, { dx, 0, dz } });
                        }
                        int tried = 0;
                        for (auto& c : cs) {
                            if (tried >= 60) break;
                            ++tried;
                            if (!P(nd[o.n].p, nd[c.m].p)) continue;                     // the game judges the span
                            ++validSpans; best[c.m] = c.g;
                            open.push({ c.f, c.m, o.n, c.g, c.dir });
                        }
                    }
                    return false;
                };
                std::vector<int> starts; for (size_t q = 0; q < nd.size(); ++q) if (nd[q].kind == 0) starts.push_back((int)q);
                V3 startDir{ 0, 0, 0 };
                for (int round = 0; round < 4 && !ok; ++round) {
                    std::vector<int> path;
                    if (!search(starts, startDir, path)) { Log("wire: no way found (%zu spots, %d probes, %d spans valid, start ports %zu, goal ports %zu)", nd.size(), probes, validSpans, SA.size(), SB.size());
                        for (auto& g : SB) { int okIn = 0, okOut = 0; for (int k = 0; k < 24; ++k) { float an = k * 0.2618f; for (float rad : { 10.0f, 20.0f }) { V3 c{ g.x + cosf(an) * rad, 0, g.z + sinf(an) * rad }; c.y = TerrainHeight(c.x, c.z); okIn += P(c, g); okOut += P(g, c); } }
                            Log("wire: goal port %.1f %.1f: spans in %d / out %d of 48", g.x, g.z, okIn, okOut); } break; }
                    bool broke = false;
                    for (size_t k = 0; k + 1 < path.size(); ++k) {
                        V3 p = nd[path[k]].p, q = nd[path[k + 1]].p;
                        if (!Build(p, q)) { Log("wire: span %.0f %.0f -> %.0f %.0f refused when built, searching again", p.x, p.z, q.x, q.z); broke = true;
                            starts = { path[k] }; nd[path[k]].kind = 0; startDir = V3{ 0, 0, 0 };   // from a real pole the game itself judges the bend (probe)
                            nd[path[k + 1]].kind = 3; break; }   // that spot is dropped from the next round
                        ++spans; if (nd[path[k + 1]].kind == 2) gx::g_wirePoles.push_back(q);
                    }
                    if (!broke) ok = true;
                }
                if (!ok && spans == 0 && j.lineType == 10) {
                    // the overhead line found no way: an underground cable of the same network (no poles, user: every booth
                    // must get its line) - straight port to port first, then the same search
                    int cs = 0; float bestCap = 1e9f, maxC = -1; int maxS = 0;
                    for (int v = 0; v < 4; ++v) { char tnv[32]; snprintf(tnv, sizeof(tnv), "eletric_ulow%d", v); if (ToolOrder(tnv) < 0) continue;   // only eletric_ulow0..2 exist: ulow3 gave a null tool and 15 faults in the line update (2026-11-29)
                        float cap = gx::LineCapacity(20, v); if (cap >= 2.0f && cap < bestCap) { bestCap = cap; cs = v; } if (cap > maxC) { maxC = cap; maxS = v; } }
                    if (bestCap > 1e8f) cs = maxS;
                    static char cname[32]; snprintf(cname, sizeof(cname), "eletric_ulow%d", cs);
                    j.lineType = 20; j.arg = 20; j.sub = cs; tn = cname;
                    Log("wire: trying underground cable %s (%.2f MW)", cname, gx::LineCapacity(20, cs));
                    for (auto& p0 : SA) { for (auto& q0 : SB) if (P(p0, q0) && Build(p0, q0)) { ok = true; ++spans; break; } if (ok) break; }
                    for (auto& n2 : nd) if (n2.kind == 3) n2.kind = 2;
                    for (int round = 0; round < 3 && !ok; ++round) {
                        std::vector<int> path;
                        if (!search(starts, V3{ 0, 0, 0 }, path)) break;
                        bool broke = false;
                        for (size_t k = 0; k + 1 < path.size(); ++k) {
                            V3 p = nd[path[k]].p, q = nd[path[k + 1]].p;
                            if (!Build(p, q)) { broke = true; starts = { path[k] }; nd[path[k]].kind = 0; nd[path[k + 1]].kind = 3; break; }
                            ++spans;
                        }
                        if (!broke) ok = true;
                    }
                }
                (void)A0; (void)cur;
                Log("wire %s: %.0f %.0f -> %.0f %.0f, %d spans, %d probes", ok ? "built" : "NOT finished", A0.x, A0.z, B.x, B.z, spans, probes);
                code = ok ? 1 : 0;
                {   std::lock_guard<std::mutex> l(g_instMx);
                    for (size_t q = at; q <= e && q < g_instN; ++q) g_instRes[q] = code;
                    g_instAt = e + 1;
                }
                gx::g_curveNow = false;
                continue;
            }
            if (j.kind == 3) {
                // a pole the plan thought free may still be blocked by something in the game: a refused wire piece whose
                // end is a pole (the next job continues the same chain) is tried again with that pole moved along the
                // line by 8 / 16 m, and the next piece then starts from where the pole really stands
                static V3 movedFrom{}, movedTo{}; static int movedChain = -1;
                if (j.chain >= 0 && j.chain == movedChain && fabsf(a.x - movedFrom.x) + fabsf(a.z - movedFrom.z) < 0.5f) a = movedTo;
                code = gx::LineRaw(j.mgr, j.lineType, j.sub, j.arg, tn, a, b);
                bool pole = false;
                { std::lock_guard<std::mutex> l(g_instMx); pole = j.chain >= 0 && at + 1 < g_inst.size() && g_inst[at + 1].chain == j.chain; }
                if (code != 1 && pole) {
                    // a middle pole: try it moved along the line and sideways; the game itself judges every spot
                    float dx = b.x - a.x, dz = b.z - a.z, L = hypotf(dx, dz), ux = dx / L, uz = dz / L;
                    const float offs[][2] = { { -8, 0 }, { 8, 0 }, { 0, 6 }, { 0, -6 }, { -16, 0 }, { 16, 0 }, { 0, 12 }, { 0, -12 }, { -8, 8 }, { -8, -8 }, { 8, 8 }, { 8, -8 } };
                    for (auto& o : offs) {
                        V3 b2{ b.x + ux * o[0] - uz * o[1], 0, b.z + uz * o[0] + ux * o[1] }; b2.y = j.absH ? j.hb : TerrainHeight(b2.x, b2.z) + j.hb;
                        if (hypotf(b2.x - a.x, b2.z - a.z) < 6) continue;
                        int c2 = gx::LineRaw(j.mgr, j.lineType, j.sub, j.arg, tn, a, b2);
                        Log("wire: pole moved %.0f / %.0f m to %.0f %.0f: %s", o[0], o[1], b2.x, b2.z, c2 == 1 ? "built" : "refused");
                        if (c2 == 1) { code = 1; movedFrom = j.b; movedTo = b2; movedChain = j.chain; break; }
                    }
                }
                if (code != 1 && !pole && j.chain >= 0) {
                    // the last piece to a building (b = its port): find a spot for one more pole round the port that the
                    // game accepts - first the span port -> spot (the building end snaps), then previous pole -> spot
                    // (user, 2026-11-18: he finished such a line by hand with a pole on the pavement edge, 19 m over a house)
                    // Find a way the way a player does (user, 2026-11-18): the game takes a span out of a port only towards
                    // the side the port faces, so first a pole c that the span port -> c reaches, then the line's end joined
                    // to c - straight, or through one more pole d. Every spot is judged by the game itself.
                    bool done = false; int tries = 0; V3 c{}; bool haveC = false;
                    auto ringPts = [&](V3 ctr, std::initializer_list<float> radii, int n) {
                        std::vector<V3> v;
                        for (float rad : radii) for (int k = 0; k < n; ++k) { float an = k * 6.2832f / n; V3 q{ ctr.x + cosf(an) * rad, 0, ctr.z + sinf(an) * rad }; q.y = TerrainHeight(q.x, q.z); v.push_back(q); }
                        return v;
                    };
                    // nearest to the line's end first
                    auto cands = ringPts(b, { 10.0f, 15.0f, 20.0f, 26.0f, 32.0f }, 24);
                    std::stable_sort(cands.begin(), cands.end(), [&](const V3& p, const V3& q) { return hypotf(p.x - a.x, p.z - a.z) < hypotf(q.x - a.x, q.z - a.z); });
                    for (auto& q : cands) {
                        if (hypotf(q.x - a.x, q.z - a.z) < 6) continue;
                        ++tries;
                        if (gx::LineRaw(j.mgr, j.lineType, j.sub, j.arg, tn, b, q) == 1) { c = q; haveC = true; break; }
                    }
                    if (haveC) {
                        Log("wire: pole by the port at %.0f %.0f (try %d)", c.x, c.z, tries);
                        if (gx::LineRaw(j.mgr, j.lineType, j.sub, j.arg, tn, a, c) == 1) done = true;
                        else {
                            V3 mid{ (a.x + c.x) / 2, 0, (a.z + c.z) / 2 };
                            for (auto& d : ringPts(mid, { 0.0f, 6.0f, 12.0f, 18.0f }, 12)) {
                                if (hypotf(d.x - a.x, d.z - a.z) < 6 || hypotf(d.x - c.x, d.z - c.z) < 6) continue;
                                ++tries;
                                if (gx::LineRaw(j.mgr, j.lineType, j.sub, j.arg, tn, d, c) != 1) continue;   // the pole joins c first
                                int c3 = gx::LineRaw(j.mgr, j.lineType, j.sub, j.arg, tn, a, d);
                                Log("wire: middle pole at %.0f %.0f (try %d): from the line %s", d.x, d.z, tries, c3 == 1 ? "built" : "refused");
                                if (c3 == 1) { done = true; break; }
                            }
                        }
                        if (done) code = 1;
                    }
                    if (!done) Log("wire: could not reach the port at %.0f %.0f (%d tries)", b.x, b.z, tries);
                }
            }
            // kind 1 with j.mgr set: another line network built like a road - rail 0xf908 (in build 26898154 at
            // G+0xf9a8; recorded from the game's rail tools 2026-11-28)
            else code = gx::LineRaw(j.kind == 1 ? (j.mgr ? j.mgr : 0xf7a0) : 0xf968, j.lineType, j.kind == 1 ? j.sub : 0, -20, tn, a, b);   // roads: sub = variant (brick 2, panel 1, bridge kind)
            if (code != 1 && j.kind == 1 && j.curve) {
                // a refused arc (often: the piece before it was refused, so there is no tangent to continue - every arc
                // after it went too, user's route 2026-12-01) is tried once more as a straight piece: the chain goes on
                gx::g_curveNow = false;
                code = gx::LineRaw(j.mgr ? j.mgr : 0xf7a0, j.lineType, j.sub, -20, tn, a, b);
                Log("arc piece %.0f %.0f -> %.0f %.0f refused, as a straight piece: %s", a.x, a.z, b.x, b.z, code == 1 ? "built" : "refused");
            }
            if (code != 1 && j.kind == 1 && (!j.mgr || j.mgr == 0xf7a0)) {   // (an arc too, after its straight try; roads only: a refused rail piece came out as an asphalt stub, 2026-12-08)
                // a refused street piece: variants asked of the game first (probe), the first it accepts is built -
                // reversed, ends moved along the line by 2-6 m, ends moved sideways by 1-2 m
                float dx = b.x - a.x, dz = b.z - a.z, L = hypotf(dx, dz), ux = dx / std::max(L, 0.01f), uz = dz / std::max(L, 0.01f);
                std::vector<std::pair<V3, V3>> vs{ { b, a } };
                // the start 0.5 m in along the piece (it snaps back onto the node): a route piece from the exact end of
                // the piece before found no node there and was refused, the same piece from 0.5 m off built (2026-12-04)
                if (L > 12) { vs.push_back({ { a.x + ux * 0.5f, a.y, a.z + uz * 0.5f }, b }); vs.push_back({ b, { a.x + ux * 0.5f, a.y, a.z + uz * 0.5f } }); }
                // a route piece keeps its ends (a moved end left a 10 m piece standing unjoined at both ends, replay
                // 2026-12-01): only the reversed variant
                if (!j.retry) for (float d : { 2.0f, 4.0f, 6.0f }) { vs.push_back({ { a.x + ux * d, a.y, a.z + uz * d }, b }); vs.push_back({ a, { b.x - ux * d, b.y, b.z - uz * d } });
                    vs.push_back({ { a.x + ux * d, a.y, a.z + uz * d }, { b.x - ux * d, b.y, b.z - uz * d } }); }
                if (!j.retry) for (float d : { 1.0f, -1.0f, 2.0f, -2.0f }) vs.push_back({ { a.x - uz * d, a.y, a.z + ux * d }, { b.x - uz * d, b.y, b.z + ux * d } });
                int tried = 0; const bool nsA = gx::g_noSnapA, nsB = gx::g_noSnapB;
                for (auto& v : vs) {
                    if (hypotf(v.second.x - v.first.x, v.second.z - v.first.z) < 9.5f) continue;
                    ++tried;
                    // a reversed variant: the ends' snap rules go with them (its end on the node was left unsnapped)
                    const bool swapped = hypotf(v.first.x - a.x, v.first.z - a.z) > hypotf(v.first.x - b.x, v.first.z - b.z);
                    gx::g_noSnapA = swapped ? nsB : nsA; gx::g_noSnapB = swapped ? nsA : nsB;
                    if (!gx::LineProbe(0xf7a0, j.lineType, j.lineType == 10 ? j.sub : 0, -20, tn, v.first, v.second)) continue;   // (a bridge keeps its kind: sub 0 built a wooden one as steel, 2026-12-04)
                    code = gx::LineRaw(0xf7a0, j.lineType, j.lineType == 10 ? j.sub : 0, -20, tn, v.first, v.second);
                    Log("street piece %.0f %.0f -> %.0f %.0f: variant %.0f %.0f -> %.0f %.0f %s", a.x, a.z, b.x, b.z, v.first.x, v.first.z, v.second.x, v.second.z, code == 1 ? "built" : "passed the probe, refused");
                    if (code == 1) break;
                }
                // last: run on 3 / 5 m past the end (a stub that stopped inside the ring road's width, 2026-12-07)
                for (float ext : { 3.0f, 5.0f }) {
                    if (code == 1 || j.retry) break;
                    const V3 e{ b.x + ux * ext, b.y, b.z + uz * ext };
                    gx::g_noSnapA = nsA; gx::g_noSnapB = nsB; ++tried;
                    if (!gx::LineProbe(0xf7a0, j.lineType, j.lineType == 10 ? j.sub : 0, -20, tn, a, e)) continue;
                    code = gx::LineRaw(0xf7a0, j.lineType, j.lineType == 10 ? j.sub : 0, -20, tn, a, e);
                    Log("street piece %.0f %.0f -> %.0f %.0f: run on %.0f m %s", a.x, a.z, b.x, b.z, ext, code == 1 ? "built" : "passed the probe, refused");
                }
                // a straight route piece the game would not take (2 of 279 on a mountain, no reason it shows): two pieces
                // over its middle, both asked of the game first. (Never aside of the line, nor an arc as two chords.)
                for (float d : { 0.0f }) {
                    if (code == 1 || !j.onBed || j.curve) break;
                    V3 m{ (a.x + b.x) / 2 - uz * d, 0, (a.z + b.z) / 2 + ux * d }; m.y = TerrainHeight(m.x, m.z);
                    if (hypotf(m.x - a.x, m.z - a.z) < 9.5f) break;
                    gx::g_noSnapA = nsA; gx::g_noSnapB = false;
                    if (!gx::LineProbe(0xf7a0, j.lineType, 0, -20, tn, a, m)) continue;
                    gx::g_noSnapA = false; gx::g_noSnapB = nsB;
                    if (!gx::LineProbe(0xf7a0, j.lineType, 0, -20, tn, m, b)) continue;
                    gx::g_noSnapA = nsA; gx::g_noSnapB = false;
                    if (gx::LineRaw(0xf7a0, j.lineType, j.sub, -20, tn, a, m) != 1) continue;
                    gx::g_noSnapA = false; gx::g_noSnapB = nsB;
                    code = gx::LineRaw(0xf7a0, j.lineType, j.sub, -20, tn, m, b);
                    Log("route piece %.0f %.0f -> %.0f %.0f: in two, %.0f m aside: %s", a.x, a.z, b.x, b.z, d, code == 1 ? "built" : "the second refused");
                }
                gx::g_noSnapA = nsA; gx::g_noSnapB = nsB;
                if (code != 1) {
                    std::string occ; char t2[8];
                    for (int k = 0; k <= 10; ++k) { snprintf(t2, sizeof(t2), "%d", Occupied(a.x + dx * k / 10, a.z + dz * k / 10)); occ += t2; }
                    void* rm = *(void**)(gx::Game() + gx::F(0xf7a0));
                    Log("street piece %.0f %.0f -> %.0f %.0f: none of %d variants accepted; occupied along it: %s; result code %d", a.x, a.z, b.x, b.z, tried, occ.c_str(), *(int*)(gx::Game() + gx::F(0x11a10))); (void)rm;
                }
            }
            if (j.curve) Log("arc piece %.0f %.0f -> %.0f %.0f: %s (noSnap %d retry %d onBed %d arcR %.0f sd %.2f %.2f ed %.2f %.2f ha %.1f hb %.1f)", a.x, a.z, b.x, b.z, code == 1 ? "built" : "refused", (int)j.noSnap, (int)j.retry, (int)j.onBed, j.arcR, j.sdx, j.sdz, j.edx, j.edz, j.ha, j.hb);
            if (j.curve && code == 1 && j.mgr == 0xf908) {      // (RE: was the arc built as an arc? the newest piece of the manager against its chord)
                BYTE* mm = *(BYTE**)(gx::Game() + gx::F(0xf908)); BYTE* v[2] = {}; BYTE* lastP = nullptr;
                if (mm && ReadMem(mm + 0x2b0, v, 16) && v[0] && v[1] > v[0] && ReadMem(v[1] - 8, &lastP, 8) && lastP) { std::vector<V3> pts;
                    if (ReadPiece(lastP, pts) && pts.size() > 2) { const V3 &p0 = pts.front(), &p1 = pts.back(); const float ch = std::max(0.1f, hypotf(p1.x - p0.x, p1.z - p0.z)); float bulge = 0;
                        for (auto& q : pts) bulge = std::max(bulge, fabsf((q.x - p0.x) * (p1.z - p0.z) - (q.z - p0.z) * (p1.x - p0.x)) / ch);
                        const float R = *(float*)((BYTE*)gx::Game() + 0) * 0 + gx::g_arcRNow; (void)R;
                        static int nb = 0; if (nb++ < 300) { const size_t n = pts.size(); const float h0 = atan2f(pts[2].z - pts[0].z, pts[2].x - pts[0].x) * 57.3f, h1 = atan2f(pts[n - 1].z - pts[n - 3].z, pts[n - 1].x - pts[n - 3].x) * 57.3f, hc = atan2f(p1.z - p0.z, p1.x - p0.x) * 57.3f;
                            Log("  built arc check: piece %.0f %.0f -> %.0f %.0f has %d points, bulge %.2f m (planned R %.0f), built start %.1f end %.1f chord %.1f planned start %.1f", p0.x, p0.z, p1.x, p1.z, (int)n, bulge, gx::g_arcRNow, h0, h1, hc, atan2f(gx::g_sdzNow, gx::g_sdxNow) * 57.3f); } } } }
            if (g_lastJobB && j.kind == 1) { *g_lastJobB = b; *g_lastJobCode = code; *g_lastJobAt = at; }
            gx::g_noSnapA = gx::g_noSnapB = gx::g_noHalves = false;
            gx::g_curveNow = false;
            if (code != 1 && j.chain >= 0) deadChain = j.chain;
            if (j.kind == 1 && (!j.type.empty() || j.ha > 1 || j.hb > 1))
                Log("instant build: road piece '%s' type %d sub %d, %.0f %.0f (h %.1f, y %.1f) -> %.0f %.0f (h %.1f, y %.1f): %s (code %d)", tn, j.lineType, j.sub, a.x, a.z, j.ha, a.y, b.x, b.z, j.hb, b.y, code == 1 ? "BUILT" : "refused", code);
            if (j.kind == 1 && j.lineType == 10) {      // (a bridge: how far the ground stands above its deck, and the least clearance under it)
                float above = -1e9f, clear = 1e9f; const float L = std::max(1.0f, hypotf(b.x - a.x, b.z - a.z));
                for (int q = 0; q <= 30; ++q) { const float f = q / 30.0f, g = TerrainHeight(a.x + (b.x - a.x) * f, a.z + (b.z - a.z) * f), deck = a.y + (b.y - a.y) * f;
                    above = std::max(above, g - deck); if (q > 1 && q < 29) clear = std::min(clear, deck - g); }
                Log("instant build: bridge %.0f m: ground above the deck up to %.1f m, least clearance in the middle %.1f m, deck ends %.1f / %.1f", L, above, clear, a.y, b.y); }
            if (code != 1 && j.kind == 1) Log("instant build: refused piece noSnap %d curve %d retry %d oneWay %d arcR %.0f", j.noSnap, (int)j.curve, (int)j.retry, j.oneWay, j.arcR);
            if (code != 1) Log("instant build: %s %.0f %.0f -> %.0f %.0f: %s (code %d)", j.kind == 1 ? "road" : j.kind == 3 ? (j.mgr == 0xfaf0 ? (j.sub >= 5 ? "sewage" : "water") : j.mgr == 0xfa98 ? "heating" : "power") : "footpath", a.x, a.z, b.x, b.z,
                               code == -300 ? "CRASH caught" : "refused by the game", code);
            diag::Count(j.kind == 1 ? "build.road" : j.kind == 3 ? (j.mgr == 0xfaf0 ? (j.sub >= 5 ? "build.sewage" : "build.water") : j.mgr == 0xfa98 ? "build.heating" : "build.power") : "build.footpath", code == 1);
        }
        { std::lock_guard<std::mutex> l(g_instMx);
          if (at < g_instN) g_instRes[at] = code;
          else if (code == 1 && at - g_instN < g_instOrig.size()) { g_instRes[g_instOrig[at - g_instN]] = 1; Log("instant build: piece built on the second try"); } }
    }
}
void DebugDumpTools() { g_dumpTools = true; }
// ---- network report (read from the game, not from screenshots) ----
// Every building in the square: its connection records (0x30 bytes from +0xa10: int kind, world position at +8,
// +0x28 = what is attached, null = nothing) and every road / footpath node in the square with the number of pieces
// ending there; a node with one piece that no building connection points to is a dead end.
// Power wiring as the game holds it (user, 2026-11-29: "not every transformer is joined to a substation - find out
// how to tell how and where the wires go and whether everything is connected"). Wire networks are line managers like
// roads: medium voltage G+0xfa20, high voltage G+0xfa18 (nodes +0x298, pieces +0x2b0 with end nodes at +0x20/+0x28).
// A building's connection record (+0x28) points at the wire node / piece it is joined to. Union-find over pieces,
// their end nodes and the buildings joined to them gives the connected parts; a substation is fed when its part holds a
// transformer, a transformer when its part holds a power plant / import.
static void PowerReport(FILE* f, V3 c, float r) {
    std::map<BYTE*, BYTE*> parent;
    std::function<BYTE*(BYTE*)> find = [&](BYTE* x) -> BYTE* {
        auto it = parent.find(x);
        if (it == parent.end()) { parent[x] = x; return x; }
        if (it->second == x) return x;
        BYTE* rt = find(it->second); parent[x] = rt; return rt;
    };
    auto unite = [&](BYTE* a, BYTE* b) { BYTE* ra = find(a); BYTE* rb = find(b); if (ra != rb) parent[ra] = rb; };
    std::map<BYTE*, int> wireNet;                  // node / piece -> 0 medium, 1 high voltage
    const int wm[2] = { 0xfa20, 0xfa18 };
    int pieces[2] = {};
    for (int k = 0; k < 2; ++k) {
        BYTE* m = nullptr; if (!ReadMem(gx::Game() + gx::F(wm[k]), &m, 8) || !m) continue;
        BYTE* nv[2]; if (ReadMem(m + 0x298, nv, 16) && nv[0] && nv[1] > nv[0])
            for (BYTE* it = nv[0]; it < nv[1]; it += 8) { BYTE* n; if (ReadMem(it, &n, 8) && n) { wireNet[n] = k; find(n); } }
        BYTE* pv[2]; if (ReadMem(m + 0x2b0, pv, 16) && pv[0] && pv[1] > pv[0])
            for (BYTE* it = pv[0]; it < pv[1]; it += 8) {
                BYTE* e; if (!ReadMem(it, &e, 8) || !e) continue;
                BYTE* en[2]; if (!ReadMem(e + 0x20, en, 16)) continue;
                wireNet[e] = k; ++pieces[k];
                if (en[0]) unite(e, en[0]);
                if (en[1]) unite(e, en[1]);
            }
    }
    typedef V3* (*NV_t)(void*, V3*); static NV_t gp = (NV_t)GetProcAddress(EngineModule(), "?GetPosition@C3D_NODE@@QEAA?AVC3DVECTOR3@@XZ");
    if (!gp) return;
    struct PB { BYTE* b; std::string name; V3 pos; int ports = 0, joined = 0; bool hv = false; };
    std::vector<PB> pbs;
    BYTE** v = nullptr; BYTE** e = nullptr;
    ReadMem(gx::Game() + gx::F(0x11b08), &v, 8); ReadMem(gx::Game() + gx::F(0x11b10), &e, 8);
    for (BYTE** it = v; it && it < e; ++it) {
        BYTE* b = nullptr; if (!ReadMem(it, &b, 8) || !b) continue;
        const char* nm = nullptr; if (!ReadMem(b + 0x318, &nm, 8) || !nm) continue;
        char name[64] = ""; ReadMem(nm, name, 63); name[63] = 0;
        V3 q{}; gp(b + 0x320, &q);     // +0x320 is the building's node: its position through C3D_NODE::GetPosition
        PB pb{ b, name, q };
        BYTE* cv[2]; if (!ReadMem(b + 0xa10, cv, 16)) continue;
        bool any = false;
        for (BYTE* cp = cv[0]; cp && cp < cv[1]; cp += gx::CS()) {
            BYTE* att = nullptr; if (!ReadMem(cp + 0x28, &att, 8)) continue;
            int kind = 0; ReadMem(cp, &kind, 4);
            auto w = att ? wireNet.find(att) : wireNet.end();
            if (w != wireNet.end()) { unite(b, att); ++pb.joined; any = true; if (w->second == 1) pb.hv = true; }
            else if (kind == 7 || kind == 8) ++pb.ports;    // a wire port left free
        }
        pb.ports += pb.joined;
        std::string low = name; for (auto& ch : low) ch = (char)tolower((unsigned char)ch);
        bool power = low.find("eletric") != std::string::npos || low.find("powerplant") != std::string::npos || low.find("power_plant") != std::string::npos;
        if (any || power) { find(b); pbs.push_back(pb); }
    }
    auto lower = [](std::string n) { for (auto& ch : n) ch = (char)tolower((unsigned char)ch); return n; };
    auto isTrafo = [&](const std::string& n) { return lower(n).find("transformator") != std::string::npos; };
    auto isSub = [&](const std::string& n) { return lower(n).find("substation") != std::string::npos; };
    auto isSource = [&](const std::string& n) { std::string l = lower(n); return l.find("powerplant") != std::string::npos || l.find("power_plant") != std::string::npos || l.find("import") != std::string::npos || l.find("customs") != std::string::npos; };
    int subs = 0, subsFed = 0, trafos = 0, trafosFed = 0;
    for (auto& pb : pbs) {
        if (fabsf(pb.pos.x - c.x) > r || fabsf(pb.pos.z - c.z) > r) continue;
        BYTE* root = find(pb.b);
        if (isSub(pb.name)) {
            ++subs; const PB* via = nullptr;
            for (auto& o : pbs) if (&o != &pb && isTrafo(o.name) && find(o.b) == root) { via = &o; break; }
            if (via) ++subsFed;
            fprintf(f, "POWER substation '%s' at %.1f %.1f: %d of %d ports wired, %s\n", pb.name.c_str(), pb.pos.x, pb.pos.z, pb.joined, pb.ports,
                    via ? "fed from a transformer" : "NOT FED (no wire path to a transformer)");
            if (via) fprintf(f, "  via transformer at %.1f %.1f\n", via->pos.x, via->pos.z);
        } else if (isTrafo(pb.name)) {
            ++trafos; bool fed = false;
            for (auto& o : pbs) if (&o != &pb && isSource(o.name) && find(o.b) == root) fed = true;
            if (fed) ++trafosFed;
            int toSubs = 0; for (auto& o : pbs) if (isSub(o.name) && find(o.b) == root) ++toSubs;
            fprintf(f, "POWER transformer '%s' at %.1f %.1f: %d of %d ports wired, high voltage %s, %s, %d substations on its wires\n", pb.name.c_str(), pb.pos.x, pb.pos.z,
                    pb.joined, pb.ports, pb.hv ? "joined" : "NOT joined", fed ? "reaches a power plant / import" : "no power plant / import on its wires", toSubs);
        }
    }
    fprintf(f, "POWER SUMMARY substations %d (fed %d), transformers %d (fed %d), wire pieces medium %d high %d\n", subs, subsFed, trafos, trafosFed, pieces[0], pieces[1]);
    Log("power report: substations %d (fed %d), transformers %d (fed %d), wire pieces medium %d high %d", subs, subsFed, trafos, trafosFed, pieces[0], pieces[1]);
}
static void NetReport(V3 c, float r) {
    std::wstring fn = GameDir() + L"DistrictPlanner.report.txt";
    FILE* f = _wfopen(fn.c_str(), L"w");
    if (!f) return;
    auto in = [&](V3 p) { return fabsf(p.x - c.x) < r && fabsf(p.z - c.z) < r; };
    typedef V3* (*NV_t)(void*, V3*); static NV_t gp = (NV_t)GetProcAddress(EngineModule(), "?GetPosition@C3D_NODE@@QEAA?AVC3DVECTOR3@@XZ");
    fprintf(f, "report of %.0f %.0f +- %.0f\n", c.x, c.z, r);
    // nodes and pieces of both networks
    struct NodeInfo { BYTE* p; V3 pos; int deg = 0; int net; bool bld = false; };
    std::vector<NodeInfo> nodes; std::vector<std::pair<BYTE*, int>> pieceSet;
    const int mgrs[2] = { 0xf7a0, 0xf968 };
    for (int ni = 0; ni < 2; ++ni) {
        BYTE* m = *(BYTE**)(gx::Game() + gx::F(mgrs[ni])); if (!m) continue;
        BYTE* nv[2]; if (ReadMem(m + 0x298, nv, 16) && nv[0] && nv[1] > nv[0])
            for (BYTE* it = nv[0]; it < nv[1]; it += 8) { BYTE* n; V3 p; if (!ReadMem(it, &n, 8) || !n || !ReadMem(n + 4, &p, 12)) continue; if (in(p)) nodes.push_back({ n, p, 0, ni }); }
        BYTE* pv[2]; if (ReadMem(m + 0x2b0, pv, 16) && pv[0] && pv[1] > pv[0])
            for (BYTE* it = pv[0]; it < pv[1]; it += 8) {
                BYTE* e; if (!ReadMem(it, &e, 8) || !e) continue;
                BYTE* en[2]; if (!ReadMem(e + 0x20, en, 16)) continue;
                pieceSet.push_back({ e, ni });
                { V3 p1{}, p2{}; if (ReadMem(en[0] + 4, &p1, 12) && ReadMem(en[1] + 4, &p2, 12) && (in(p1) || in(p2)))
                {   // how far the piece bends off its chord (an arc where a straight piece was meant shows here)
                    std::vector<V3> pts; float bend = 0;
                    if (ReadPiece(e, pts)) for (auto& q : pts) {
                        float dx = p2.x - p1.x, dz = p2.z - p1.z, l = std::max(0.01f, hypotf(dx, dz));
                        bend = std::max(bend, fabsf((q.x - p1.x) * dz - (q.z - p1.z) * dx) / l);
                    }
                    fprintf(f, "PIECE %s %.1f %.1f -> %.1f %.1f bend %.1f\n", ni ? "footpath" : "road", p1.x, p1.z, p2.x, p2.z, bend); } }
                for (auto& nd : nodes) if (nd.p == en[0] || nd.p == en[1]) ++nd.deg;
            }
    }
    // buildings
    int nb = 0, cTot[2] = {}, cFree[2] = {};          // [0] road connections (kind 0), [1] pedestrian (kind 2)
    BYTE** v = *(BYTE***)(gx::Game() + gx::F(0x11b08)); BYTE** e = *(BYTE***)(gx::Game() + gx::F(0x11b10));
    for (BYTE** it = v; it && it < e; ++it) {
        BYTE* b = nullptr; if (!ReadMem(it, &b, 8) || !b) continue;
        const char* nm = nullptr; if (!ReadMem(b + 0x318, &nm, 8) || !nm) continue;
        V3 q{}; gp(b + 0x320, &q); if (!in(q)) continue;
        char name[64] = ""; ReadMem(nm, name, 63); name[63] = 0;
        BYTE* cv[2]; if (!ReadMem(b + 0xa10, cv, 16)) continue;
        ++nb;
        fprintf(f, "B '%s' at %.1f %.1f\n", name, q.x, q.z);
        for (BYTE* cp = cv[0]; cp && cp < cv[1]; cp += gx::CS()) {
            int kind = 0; V3 p{}; BYTE* att = nullptr;
            if (!ReadMem(cp, &kind, 4) || !ReadMem(cp + 8, &p, 12) || !ReadMem(cp + 0x28, &att, 8)) continue;
            const char* what = "-";
            if (att) {
                what = "other";
                for (auto& nd : nodes) if (nd.p == att) { nd.bld = true; what = nd.net ? "path node" : "road node"; }
                if (!strcmp(what, "other")) for (auto& pc : pieceSet) if (pc.first == att) { what = pc.second ? "path piece" : "road piece"; break; }
            }
            if (kind == 0 || kind == 2) { ++cTot[kind / 2]; if (!att) ++cFree[kind / 2]; if (att) for (auto& nd : nodes) if (nd.net == kind / 2 && hypotf(nd.pos.x - p.x, nd.pos.z - p.z) < 2.5f) nd.bld = true; }
            fprintf(f, "  conn kind %d at %.1f %.1f h %.1f: %s\n", kind, p.x, p.z, p.y - TerrainHeight(p.x, p.z), att ? what : "NOT JOINED");
        }
    }
    int dead[2] = {};
    // a footpath end on a road node is the footpath joined to the street, not a dead end
    for (auto& nd : nodes) if (nd.net == 1 && nd.deg == 1) for (auto& rn : nodes) if (rn.net == 0 && hypotf(rn.pos.x - nd.pos.x, rn.pos.z - nd.pos.z) < 1.0f) { nd.bld = true; break; }
    for (auto& nd : nodes) if (nd.deg == 1 && !nd.bld) { ++dead[nd.net]; fprintf(f, "DEAD END %s at %.1f %.1f\n", nd.net ? "footpath" : "road", nd.pos.x, nd.pos.z); }
    for (auto& nd : nodes) if (nd.deg >= 3) fprintf(f, "JUNCTION %s at %.1f %.1f, %d pieces\n", nd.net ? "footpath" : "road", nd.pos.x, nd.pos.z, nd.deg);
    fprintf(f, "SUMMARY buildings %d, road conns %d (%d not joined), pedestrian conns %d (%d not joined), road dead ends %d, footpath dead ends %d\n",
            nb, cTot[0], cFree[0], cTot[1], cFree[1], dead[0], dead[1]);
    PowerReport(f, c, r);
    fclose(f);
    Log("net report %.0f %.0f +- %.0f: buildings %d, road conns %d (%d not joined), pedestrian %d (%d not joined), dead ends road %d footpath %d",
        c.x, c.z, r, nb, cTot[0], cFree[0], cTot[1], cFree[1], dead[0], dead[1]);
}

typedef V3* (*NodeVec_t)(void*, V3*);
static bool ReadWorldBld(BYTE* b, NodeVec_t gp, NodeVec_t gr, char* nm, V3& pos, float& yaw) {
    __try {
        BYTE* t = *(BYTE**)(b + 0x318); if (!t) return false;
        strncpy(nm, (const char*)t, 63); nm[63] = 0;
        V3 p{}, r{}; gp(b + 0x320, &p); gr(b + 0x320, &r);
        pos = p; yaw = r.y;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// Network manager (game+mgrOffset): vector +0x298 = nodes (position vec3 at +0x4), vector +0x2b0 = pieces
// (end nodes at +0x20 / +0x28, curve points: vector +0x8/+0x10 of 0x18-byte records starting with the vec3).
static bool ReadPiece(BYTE* e, std::vector<V3>& pts) {
    __try {
        BYTE* b = *(BYTE**)(e + 0x8); BYTE* en = *(BYTE**)(e + 0x10);
        if (b && en > b && (en - b) % 0x18 == 0 && (en - b) / 0x18 < 2000)
            for (BYTE* q = b; q < en; q += 0x18) pts.push_back(*(V3*)q);
        if (pts.size() < 2) {
            pts.clear();
            BYTE* n1 = *(BYTE**)(e + 0x20); BYTE* n2 = *(BYTE**)(e + 0x28);
            if (!n1 || !n2) return false;
            pts.push_back(*(V3*)(n1 + 4)); pts.push_back(*(V3*)(n2 + 4));
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void ListNetLines(int mgrOffset, std::vector<std::vector<V3>>& out) {
    out.clear();
    if (!gx::Supported()) return;
    BYTE* m = *(BYTE**)(gx::Game() + gx::F(mgrOffset));
    if (!m) return;
    BYTE* v[2]; if (!ReadMem(m + 0x2b0, v, 16) || !v[0] || v[1] <= v[0]) return;
    for (BYTE* it = v[0]; it < v[1]; it += 8) {
        BYTE* e; if (!ReadMem(it, &e, 8) || !e) continue;
        std::vector<V3> pts;
        if (ReadPiece(e, pts)) out.push_back(pts);
    }
}

void ListNetPieces(int mgrOffset, std::vector<NetPiece>& pieces, std::vector<NetNode>& nodes) {
    pieces.clear(); nodes.clear();
    if (!gx::Supported()) return;
    BYTE* m = *(BYTE**)(gx::Game() + gx::F(mgrOffset));
    if (!m) return;
    BYTE* v[2]; if (!ReadMem(m + 0x2b0, v, 16) || !v[0] || v[1] <= v[0] || (v[1] - v[0]) / 8 > 400000) return;
    std::map<UINT64, int> idx;
    for (BYTE* it = v[0]; it < v[1]; it += 8) {
        BYTE* e; if (!ReadMem(it, &e, 8) || !e) continue;
        NetPiece P; if (!ReadPiece(e, P.pts) || P.pts.size() < 2) continue;
        // the road kind: int at +0x120 (0 gravel, 1 asphalt, 2 with pavements, 3 trolleybus, 4 tram, 8 one lane - one
        // piece of each built and compared, 2026-12-01; +0x108 is the speed limit 60 / 80 / 110)
        if (mgrOffset == 0xf7a0) {   // one-way: 1 from the start node to the end node, 2 the other way; told here as the order of pts
            ReadMem(e + 0x120, &P.type, 4); ReadMem(e + 0x1bc, &P.oneway, 4);
            BYTE* s = nullptr; V3 sp; if ((P.oneway == 1 || P.oneway == 2) && ReadMem(e + 0x20, &s, 8) && s && ReadMem(s + 4, &sp, 12)
                && hypotf(P.pts.back().x - sp.x, P.pts.back().z - sp.z) < hypotf(P.pts.front().x - sp.x, P.pts.front().z - sp.z)) P.oneway = 3 - P.oneway;
        }
        BYTE* nd[2] = {}; ReadMem(e + 0x20, nd, 16);
        for (int k = 0; k < 2; ++k) {
            V3 np; if (!nd[k] || !ReadMem(nd[k] + 4, &np, 12)) continue;
            UINT64 key = (UINT64)nd[k]; (k ? P.n2 : P.n1) = key;
            auto f = idx.find(key);
            if (f == idx.end()) { idx[key] = (int)nodes.size(); nodes.push_back({ np, 1 }); } else nodes[f->second].deg++;
            // the node at the nearer curve end becomes that end
            V3& a = P.pts.front(); V3& b = P.pts.back();
            float da = hypotf(a.x - np.x, a.z - np.z), db = hypotf(b.x - np.x, b.z - np.z);
            if (std::min(da, db) > 0.2f && std::min(da, db) < 30) { if (da < db) P.pts.insert(P.pts.begin(), np); else P.pts.push_back(np); }
        }
        pieces.push_back(std::move(P));
    }
}
void DumpRoadMgr(const char* tag) {
    if (!gx::Supported()) return;
    BYTE* G = gx::Game(); BYTE* m = *(BYTE**)(G + gx::F(0xf7a0)); if (!m) return;
    static BYTE buf[0x1000 + 0x1000];
    if (!ReadMem(m, buf, 0x1000) || !ReadMem(G + gx::F(0xf000), buf + 0x1000, 0x1000)) return;
    char fn[64]; snprintf(fn, sizeof(fn), "DistrictPlanner.mgr_%s.bin", tag);
    std::wstring w = GameDir(); for (const char* c = fn; *c; ++c) w += (wchar_t)*c;
    if (FILE* f = _wfopen(w.c_str(), L"wb")) { fwrite(buf, 1, sizeof(buf), f); fclose(f); }
    Log("mgrdump %s: mgr %p", tag, m);
}
void RoadFields(V3 c, float r, int setOff, int setVal) {
    if (!gx::Supported()) return;
    BYTE* m = *(BYTE**)(gx::Game() + gx::F(0xf7a0)); if (!m) return;
    BYTE* v[2]; if (!ReadMem(m + 0x2b0, v, 16) || !v[0] || v[1] <= v[0]) return;
    for (BYTE* it = v[0]; it < v[1]; it += 8) {
        BYTE* e; if (!ReadMem(it, &e, 8) || !e) continue;
        std::vector<V3> pts; if (!ReadPiece(e, pts) || pts.size() < 2) continue;
        bool nearP = false; for (auto& q : pts) if (hypotf(q.x - c.x, q.z - c.z) < r) nearP = true;
        if (!nearP) continue;
        int w[256]; if (!ReadMem(e, w, sizeof(w))) continue;
        std::string s; char b[24];
        for (int k = 0; k < 256; ++k) { if (k % 16 == 0) { snprintf(b, sizeof(b), "\n  +%03x:", k * 4); s += b; } snprintf(b, sizeof(b), " %x", w[k]); s += b; }
        Log("roadfield piece %.0f,%.0f -> %.0f,%.0f:%s", pts.front().x, pts.front().z, pts.back().x, pts.back().z, s.c_str());
        if (setOff >= 0) { DWORD old; if (VirtualProtect(e + setOff, 4, PAGE_READWRITE, &old)) *(int*)(e + setOff) = setVal; Log("roadfield: +%x set to %d", setOff, setVal); }
    }
}
// A building's road exit not joined to a road (connection kind 0, +0x28 null): the game itself is asked (probe) for a
// driveway - one straight piece to any point of a road within 70 m, else two pieces through a spot round the exit
// (bend <= 60 deg). Only what the game accepts is built.
// read back from the game: the road connection record at ex has something attached (+0x28)
static bool ExitJoined(BYTE* bl, V3 ex) {
    BYTE* cv[2]; if (!ReadMem(bl + 0xa10, cv, 16)) return false;
    for (BYTE* c = cv[0]; c && c < cv[1]; c += gx::CS()) {
        int kind; V3 p; void* att;
        if (!ReadMem(c, &kind, 4) || !ReadMem(c + 8, &p, 12) || !ReadMem(c + 0x28, &att, 8)) continue;
        if (kind == 0 && hypotf(p.x - ex.x, p.z - ex.z) < 1.0f) return att != nullptr;
    }
    return false;
}
static bool RoadRepair(V3 at, int roadType) {
    int n = gx::NearBuildings(at, 4.0f);
    BYTE* bl = nullptr;
    for (int q = 0; q < n; ++q) { V3 p{}; static NodeVec_t gp = (NodeVec_t)GetProcAddress(EngineModule(), "?GetPosition@C3D_NODE@@QEAA?AVC3DVECTOR3@@XZ"); gp(gx::g_near[q] + 0x320, &p); if (hypotf(p.x - at.x, p.z - at.z) < 2.5f) { bl = gx::g_near[q]; break; } }
    if (!bl) { Log("road repair: no building at %.0f %.0f", at.x, at.z); return false; }
    const char* nm = *(const char**)(bl + 0x318);
    std::vector<V3> exits; bool joined = false;
    {   BYTE* c0 = *(BYTE**)(bl + 0xa10); BYTE* c1 = *(BYTE**)(bl + 0xa18);
        for (BYTE* c = c0; c && c < c1; c += gx::CS()) if (*(int*)c == 0) { if (*(void**)(c + 0x28)) joined = true; else exits.push_back(*(V3*)(c + 8)); } }
    if (joined || exits.empty()) return true;
    const char* tn = roadType < 0 ? "road_mud" : roadType == 0 ? "road_gravel" : roadType == 2 ? "road_asphaltside" : "road_asphalt";
    std::vector<std::vector<V3>> L; ListNetLines(0xf7a0, L);
    int probes = 0;
    // every probe leaves the game's preview of the piece in memory (in-game 2026-11-30: ~48 000 probes in one big
    // build took ~2.7 GB and the PC froze swapping): at most 24 per building and ~1500 per build (g_repairBudget)
    auto P = [&](V3 p, V3 q) {
        if (probes >= 24 || g_repairBudget <= 0) return false;
        ++probes; --g_repairBudget; return gx::LineProbe(0xf7a0, roadType, 0, -20, tn, p, q);
    };
    auto Bd = [&](V3 p, V3 q) { return gx::LineRaw(0xf7a0, roadType, 0, -20, tn, p, q) == 1; };
    for (auto& ex : exits) {
        std::vector<V3> T;
        for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) {
            float dx = l[k + 1].x - l[k].x, dz = l[k + 1].z - l[k].z, len = hypotf(dx, dz);
            for (float t = 0; t <= len; t += 4) { V3 p{ l[k].x + dx * t / std::max(len, 0.01f), 0, l[k].z + dz * t / std::max(len, 0.01f) }; float d = hypotf(p.x - ex.x, p.z - ex.z); if (d >= 9 && d <= 70) { p.y = TerrainHeight(p.x, p.z); T.push_back(p); } }
        }
        std::sort(T.begin(), T.end(), [&](const V3& p, const V3& q) { return hypotf(p.x - ex.x, p.z - ex.z) < hypotf(q.x - ex.x, q.z - ex.z); });
        for (size_t k = 0; k < T.size() && k < 80; ++k) if (P(ex, T[k]) && Bd(ex, T[k])) {
            bool att = ExitJoined(bl, ex);
            Log("road repair: '%s' straight driveway %.0f m built, exit %s (%d probes)", nm, hypotf(T[k].x - ex.x, T[k].z - ex.z), att ? "attached" : "NOT ATTACHED - dead end", probes);
            diag::Count("road.exit_attached", att);
            return att;
        }
        for (float rad : { 12.0f, 18.0f, 25.0f }) for (int a2 = 0; a2 < 24; ++a2) {
            float an = a2 * 0.2618f; V3 m{ ex.x + cosf(an) * rad, 0, ex.z + sinf(an) * rad }; m.y = TerrainHeight(m.x, m.z);
            if (!P(ex, m)) continue;
            int tried = 0;
            for (auto& t : T) {
                float d1x = m.x - ex.x, d1z = m.z - ex.z, d2x = t.x - m.x, d2z = t.z - m.z, l2 = hypotf(d2x, d2z);
                if (l2 < 9 || (d1x * d2x + d1z * d2z) / (rad * l2) < 0.5f) continue;
                if (++tried > 20) break;
                if (!P(m, t)) continue;
                if (!Bd(ex, m)) break;
                bool ok2 = Bd(m, t) && ExitJoined(bl, ex);
                diag::Count("road.exit_attached", ok2);
                Log("road repair: '%s' joined through a bend, %.0f + %.0f m: %s (%d probes)", nm, rad, l2, ok2 ? "built" : "second piece REFUSED", probes);
                return ok2;
            }
        }
    }
    Log("road repair: '%s' at %.0f %.0f - no driveway the game accepts (%d probes)", nm, at.x, at.z, probes);
    return false;
}
// Footpath entrances (connection kind 2) of the building standing at `at` that the game left unattached
// (+0x28 null) get a footpath to the nearest footpath net point the game accepts (probe first) - straight, else
// through one bend. Parks (user, 2026-12-05: "the footpath is there but not joined to the monument"): the planned
// links were refused when the game snapped their start onto a path. Returns true when every entrance is attached.
static bool PedJoined(BYTE* bl, V3 ex) {
    BYTE* cv[2]; if (!ReadMem(bl + 0xa10, cv, 16)) return false;
    for (BYTE* c = cv[0]; c && c < cv[1]; c += gx::CS()) {
        int kind; V3 p; void* att;
        if (!ReadMem(c, &kind, 4) || !ReadMem(c + 8, &p, 12) || !ReadMem(c + 0x28, &att, 8)) continue;
        if (kind == 2 && hypotf(p.x - ex.x, p.z - ex.z) < 1.0f) return att != nullptr;
    }
    return false;
}
static bool PedRepair(V3 at, int pathType, int want) {   // want: entrances that must be joined (0 = all)
    int n = gx::NearBuildings(at, 4.0f);
    BYTE* bl = nullptr;
    static NodeVec_t gp = (NodeVec_t)GetProcAddress(EngineModule(), "?GetPosition@C3D_NODE@@QEAA?AVC3DVECTOR3@@XZ");
    for (int q = 0; q < n && gp; ++q) { V3 p{}; gp(gx::g_near[q] + 0x320, &p); if (hypotf(p.x - at.x, p.z - at.z) < 2.5f) { bl = gx::g_near[q]; break; } }
    if (!bl) { Log("path repair: no building at %.0f %.0f", at.x, at.z); return false; }
    const char* nm = *(const char**)(bl + 0x318);
    std::vector<V3> loose; int joinedNow = 0, total = 0;
    {   BYTE* c0 = *(BYTE**)(bl + 0xa10); BYTE* c1 = *(BYTE**)(bl + 0xa18);
        for (BYTE* c = c0; c && c < c1; c += gx::CS()) if (*(int*)c == 2) { ++total; if (*(void**)(c + 0x28)) ++joinedNow; else loose.push_back(*(V3*)(c + 8)); } }
    int need = want > 0 ? std::min(want, total) : total;
    if (joinedNow >= need) return true;
    // entrances of one object closer than 8 m share a link: the game attaches both to one piece
    const char* tn = pathType < 0 ? "pedestrianway_mud" : pathType == 0 ? "pedestrianway" : "pedestrianway_asplhalt";
    std::vector<std::vector<V3>> L; ListNetLines(0xf968, L);
    int probes = 0, fixed = 0;
    auto P = [&](V3 p, V3 q) { if (probes >= 30 || g_repairBudget <= 0) return false; ++probes; --g_repairBudget; return gx::LineProbe(0xf968, pathType, 0, -20, tn, p, q); };
    auto Bd = [&](V3 p, V3 q) { return gx::LineRaw(0xf968, pathType, 0, -20, tn, p, q) == 1; };
    for (auto& ex : loose) {
        if (joinedNow + fixed >= need) break;
        if (PedJoined(bl, ex)) { ++fixed; continue; }       // joined by the previous entrance's link
        std::vector<V3> T;
        for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) {
            float dx = l[k + 1].x - l[k].x, dz = l[k + 1].z - l[k].z, len = hypotf(dx, dz);
            // not within 3 m of the line's free ends (a piece drawn to a free end is bent into its continuation - loops)
            float t0 = k == 0 ? 3.0f : 0.0f, t1 = k + 2 == l.size() ? len - 3.0f : len;
            for (float t = t0; t <= t1; t += 2.5f) { V3 p{ l[k].x + dx * t / std::max(len, 0.01f), 0, l[k].z + dz * t / std::max(len, 0.01f) }; float d = hypotf(p.x - ex.x, p.z - ex.z); if (d >= 6 && d <= 25) { p.y = TerrainHeight(p.x, p.z); T.push_back(p); } }
        }
        std::sort(T.begin(), T.end(), [&](const V3& p, const V3& q) { return hypotf(p.x - ex.x, p.z - ex.z) < hypotf(q.x - ex.x, q.z - ex.z); });
        bool ok = false;
        // straight only along the entrance's facing (outward from the object): the game bends a piece that leaves
        // sideways into a loop (park statues, 2026-12-05)
        float fx = ex.x - at.x, fz = ex.z - at.z, fl = hypotf(fx, fz);
        auto facing = [&](const V3& q) { float lx = q.x - ex.x, lz = q.z - ex.z, ll = hypotf(lx, lz); return fl < 0.1f || ll < 0.1f || (lx * fx + lz * fz) / (fl * ll) >= 0.7f; };
        for (size_t k = 0, n = 0; k < T.size() && n < 20 && !ok; ++k) { if (!facing(T[k])) continue; ++n; if (P(ex, T[k]) && Bd(ex, T[k])) ok = PedJoined(bl, ex); }
        for (float rad : { 7.0f, 10.0f }) for (int a2 = 0; a2 < 16 && !ok; ++a2) {
            float an = a2 * 0.3927f; V3 m{ ex.x + cosf(an) * rad, 0, ex.z + sinf(an) * rad }; m.y = TerrainHeight(m.x, m.z);
            if (!facing(m) || !P(ex, m)) continue;
            for (size_t k = 0, tried = 0; k < T.size() && tried < 8; ++k) {
                float d1x = m.x - ex.x, d1z = m.z - ex.z, d2x = T[k].x - m.x, d2z = T[k].z - m.z, l2 = hypotf(d2x, d2z);
                if (l2 < 6 || (d1x * d2x + d1z * d2z) / (rad * l2) < 0.3f) continue;
                ++tried;
                if (!P(m, T[k])) continue;
                if (Bd(ex, m)) { Bd(m, T[k]); ok = PedJoined(bl, ex); }
                break;
            }
        }
        if (ok) ++fixed;
        Log("path repair: '%s' entrance %.1f %.1f %s (%d probes)", nm, ex.x, ex.z, ok ? "joined" : "NOT JOINED", probes);
    }
    diag::Count("path.entrance_attached", joinedNow + fixed >= need);
    return joinedNow + fixed >= need;
}
void ListBuildings(std::vector<WorldBld>& out) {
    out.clear();
    if (!gx::Supported()) return;
    static NodeVec_t gp = nullptr, gr = nullptr;
    if (!gp) {
        HMODULE c3d = EngineModule();
        gp = (NodeVec_t)GetProcAddress(c3d, "?GetPosition@C3D_NODE@@QEAA?AVC3DVECTOR3@@XZ");
        gr = (NodeVec_t)GetProcAddress(c3d, "?GetRotation@C3D_NODE@@QEAA?AVC3DVECTOR3@@XZ");
        if (!gp || !gr) { Log("ListBuildings: C3D_NODE getters not found"); return; }
    }
    BYTE** v = *(BYTE***)(gx::Game() + gx::F(0x11b08)); BYTE** e = *(BYTE***)(gx::Game() + gx::F(0x11b10));
    for (BYTE** it = v; it && it < e; ++it) {
        char nm[64]; WorldBld w;
        if (!*it || !ReadWorldBld(*it, gp, gr, nm, w.pos, w.yaw)) continue;
        w.id = strncmp(nm, "MIRRORZ_", 8) == 0 ? std::string(nm + 8) : std::string(nm);
        out.push_back(w);
    }
}
void ZoneScan(std::vector<ZoneBld>& out) {
    out.clear();
    if (!gx::Supported()) return;
    static NodeVec_t gp = nullptr, gr = nullptr;
    if (!gp) { HMODULE c3d = EngineModule(); gp = (NodeVec_t)GetProcAddress(c3d, "?GetPosition@C3D_NODE@@QEAA?AVC3DVECTOR3@@XZ"); gr = (NodeVec_t)GetProcAddress(c3d, "?GetRotation@C3D_NODE@@QEAA?AVC3DVECTOR3@@XZ"); if (!gp || !gr) return; }
    BYTE** v = *(BYTE***)(gx::Game() + gx::F(0x11b08)); BYTE** e = *(BYTE***)(gx::Game() + gx::F(0x11b10));
    for (BYTE** it = v; it && it < e; ++it) {
        BYTE* b = *it; char nm[64]; ZoneBld z; float yaw;
        if (!b || !ReadWorldBld(b, gp, gr, nm, z.pos, yaw)) continue;
        z.ptr = (uintptr_t)b; z.mirror = strncmp(nm, "MIRRORZ_", 8) == 0;
        z.id = z.mirror ? std::string(nm + 8) : std::string(nm);
        z.yaw = yaw;
        {   BYTE* cv[2] = {}; ReadMem(b + 0xa10, cv, 16);
            if (cv[0] && cv[1] > cv[0] && (size_t)(cv[1] - cv[0]) / gx::CS() < 200)
                for (BYTE* c = cv[0]; c < cv[1]; c += gx::CS()) {
                    ZoneConn zc; void* att = nullptr;
                    if (!ReadMem(c, &zc.kind, 4) || !ReadMem(c + 8, &zc.p, 12) || !ReadMem(c + 0x28, &att, 8)) continue;
                    if (!(fabsf(zc.p.x) < 20000 && fabsf(zc.p.z) < 20000)) continue;
                    zc.att = att != nullptr; z.conns.push_back(zc);
                } }
        BYTE act = 0; ReadMem(b + 0xe58, &act, 1); z.site = act == 1;
        ReadMem(b + 0xc40, &z.wNow, 4); ReadMem(b + 0xdec, &z.wNeed, 4);
        if (z.wNow < 0 || z.wNow > 100000) z.wNow = 0;
        if (z.wNeed < 0 || z.wNeed > 100000) z.wNeed = 0;
        // people living there (checked against the game's house window 2026-12-01: "working-age citizens 35 / 50"):
        // +0x140c int = adults (what the capacity counts); the vector of person pointers at +0xbc0 = everyone, children
        // too (48). At a workplace the same vector holds its workers (+0xc40 = its size), so only where no jobs.
        if (z.wNeed == 0) { BYTE* pv[2] = {}; ReadMem(b + 0xbc0, pv, 16);
            if (pv[0] && pv[1] > pv[0] && (size_t)(pv[1] - pv[0]) % 8 == 0 && (size_t)(pv[1] - pv[0]) / 8 < 5000) z.liveAll = (int)((pv[1] - pv[0]) / 8);
            ReadMem(b + 0x140c, &z.live, 4); if (z.live < 0 || z.live > 5000) z.live = 0; }
        BYTE* s0 = nullptr; BYTE* s1 = nullptr; ReadMem(b + 0x610, &s0, 8); ReadMem(b + 0x618, &s1, 8);
        size_t ns = (s0 && s1 > s0 && (size_t)(s1 - s0) % 0x21b8 == 0) ? (size_t)(s1 - s0) / 0x21b8 : 0;
        for (size_t k = 0; k < ns && k < 32; ++k) {
            BYTE* rec = s0 + k * 0x21b8; BYTE* e0 = nullptr; BYTE* e1 = nullptr;
            ReadMem(rec + 8, &e0, 8); ReadMem(rec + 0x10, &e1, 8);
            size_t ne = (e0 && e1 > e0 && (size_t)(e1 - e0) % 16 == 0) ? (size_t)(e1 - e0) / 16 : 0;
            for (size_t q = 0; q < ne && q < 64; ++q) {
                BYTE* res = nullptr; float have = 0, need = 0; char rn[40] = {};
                ReadMem(e0 + q * 16, &res, 8); ReadMem(e0 + q * 16 + 8, &have, 4); ReadMem(e0 + q * 16 + 12, &need, 4);
                if (!res || !ReadMem(res, rn, 39) || !(need >= 0 && need < 1e7f) || !(have >= 0 && have < 1e7f)) continue;
                bool found = false;
                for (auto& c : z.cost) if (c.res == rn) { c.have += have; c.need += need; found = true; }
                if (!found) z.cost.push_back({ rn, have, need });
            }
        }
        out.push_back(z);
    }
}
bool VehiclePrices(std::map<std::string, std::pair<int, int>>& out) {
    out.clear();
    if (!gx::Supported()) return false;
    BYTE* v[2] = {}; if (!ReadMem(gx::Game() + 0x128f8, v, 16) || !v[0] || v[1] <= v[0] || (v[1] - v[0]) % 0xa0c8 || (v[1] - v[0]) / 0xa0c8 > 5000) return false;
    for (BYTE* r = v[0]; r < v[1]; r += 0xa0c8) {
        char nm[129] = {}; int usd = 0, rub = 0;
        if (!ReadMem(r + 0x200, nm, 128) || !nm[0] || !ReadMem(r + 0x860c, &usd, 4) || !ReadMem(r + 0x8610, &rub, 4)) continue;
        std::string k = nm; for (auto& c : k) c = (char)tolower((unsigned char)c);
        // the game's price (exe 0x418830): the vehicle's resource list (+0x8618, records {resource*, amount float}) at
        // the resources' purchase prices (+0x5c roubles, +0x58 dollars; x0.45 when resource+0x44 == -1), x1.27 for
        // roubles when it is sold for dollars too, x0.65 for dollars when sold for roubles too
        BYTE* rv[2] = {}; double pr = 0, pu = 0;
        if (ReadMem(r + 0x8618, rv, 16) && rv[0] && rv[1] > rv[0] && (rv[1] - rv[0]) / 16 < 64)
            for (BYTE* e = rv[0]; e < rv[1]; e += 16) {
                BYTE* res = nullptr; float amt = 0, p5c = 0, p58 = 0; int f44 = 0;
                if (!ReadMem(e, &res, 8) || !res || !ReadMem(e + 8, &amt, 4) || !ReadMem(res + 0x5c, &p5c, 4) || !ReadMem(res + 0x58, &p58, 4) || !ReadMem(res + 0x44, &f44, 4)) continue;
                pr += (double)amt * p5c * (f44 == -1 ? 0.45 : 1.0); pu += (double)amt * p58;
            }
        if (usd > 0) pr *= 1.27; if (rub > 0) pu *= 0.65;
        out[k] = { rub > 0 ? (int)lround(pr) : 0, usd > 0 ? (int)lround(pu) : 0 };
    }
    return !out.empty();
}
bool ResourcePrices(std::vector<std::pair<std::string, std::array<float, 4>>>& out) {
    out.clear();
    if (!gx::Supported()) return false;
    BYTE* G = gx::Game(); BYTE* p0 = nullptr; BYTE* p1 = nullptr;
    // the resource list was found at G+0x11560 in build 26898154 (DistrictPlanner.resdump); checked by its first name
    ReadMem(G + 0x11560, &p0, 8); ReadMem(G + 0x11568, &p1, 8);
    if (!p0 || p1 <= p0 || (p1 - p0) / 8 > 400) return false;
    for (BYTE** it = (BYTE**)p0; it < (BYTE**)p1; ++it) {
        BYTE* r = nullptr; if (!ReadMem(it, &r, 8) || (UINT64)r < 0x10000 || (UINT64)r >= 0x7fffffffffffull) continue;     // (the list holds an all-ones entry: reading it raised a first-chance fault every time)
        char nm[40] = {}; if (!ReadMem(r, nm, 39) || !nm[0]) continue;
        std::array<float, 4> pr{}; ReadMem(r + 0x58, pr.data(), 16);
        out.push_back({ nm, pr });
    }
    return !out.empty() && (out[0].first == "eletric" || out[0].first == "workers");
}
// Debug: per building type, the values the game uses for node load (power +0x10f8, heat +0x1060 are pointers to floats).
void DebugDumpLoad() { g_dumpLoad = true; }
// ---- debug: find where the network managers keep world positions of their pieces ----
std::atomic<bool> g_dumpRoads{ false };
void DebugDumpRoads() { g_dumpRoads = true; }
static bool ReadMem(const void* p, void* out, size_t n) { __try { memcpy(out, p, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static bool OnGround(const float* f) {
    if (!(fabsf(f[0]) < 12000 && fabsf(f[2]) < 12000 && fabsf(f[0]) + fabsf(f[2]) > 1)) return false;
    return fabsf(TerrainHeight(f[0], f[2]) - f[1]) < 4.0f;
}
static void DumpRoadsNow() {
    BYTE* G = gx::Game();
    for (int mo = 0xf700; mo <= 0xfb40; mo += 8) {     // every pointer here that looks like a network manager
        BYTE* m0; if (!ReadMem(G + mo, &m0, 8) || (UINT64)m0 < 0x10000) continue;
        BYTE* vv[2]; if (!ReadMem(m0 + 0x2b0, vv, 16) || !vv[0] || vv[1] < vv[0] || (vv[1] - vv[0]) % 8 || (vv[1] - vv[0]) / 8 > 200000) continue;
        BYTE* nn[2]; if (!ReadMem(m0 + 0x298, nn, 16)) continue;
        int pieces = (int)((vv[1] - vv[0]) / 8), nodes = nn[0] && nn[1] > nn[0] ? (int)((nn[1] - nn[0]) / 8) : 0;
        if (pieces > 20000 || nodes <= 0 || nodes > 20000) continue;
        Log("NETSCAN G+0x%x: pieces %d, nodes %d", mo, pieces, nodes);
    }
    {   // first (old) and last (newest) road piece, raw: looking for a "still a construction site" field
        BYTE* m = *(BYTE**)(G + gx::F(0xf7a0)); BYTE* v[2];
        if (m && ReadMem(m + 0x2b0, v, 16) && v[0] && v[1] > v[0]) {
            BYTE* first; BYTE* last;
            if (ReadMem(v[0], &first, 8) && ReadMem(v[1] - 8, &last, 8)) for (int w = 0; w < 2; ++w) {
                BYTE* e = w ? last : first; BYTE buf[0x300];
                if (!ReadMem(e, buf, sizeof(buf))) continue;
                for (int o = 0; o < 0x300; o += 32) {
                    const unsigned* q = (const unsigned*)(buf + o);
                    Log("PIECE %s +%03x: %08x %08x %08x %08x %08x %08x %08x %08x", w ? "new" : "old", o, q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7]);
                }
            }
        }
    }
    const int mgrs[] = { 0xf7a0, 0xf968 };
    for (int mo : mgrs) {
        BYTE* m = *(BYTE**)(G + mo);
        Log("NET mgr G+0x%x = %p", mo, m);
        if (!m) continue;
        for (int vo : { 0x260, 0x278, 0x298, 0x2b0, 0x2d0 }) {
            BYTE* v[2]; if (!ReadMem(m + vo, v, 16) || !v[0] || v[1] <= v[0]) { Log("  vec +0x%x empty", vo); continue; }
            size_t n = (size_t)(v[1] - v[0]) / 8;
            int direct[0x200] = {}, ind[0x80][0x20] = {}; int seen = 0;
            for (size_t i = 0; i < n && seen < 300; ++i) {
                BYTE* e; if (!ReadMem(v[0] + i * 8, &e, 8) || !e) continue;
                BYTE buf[0x800]; if (!ReadMem(e, buf, sizeof(buf))) continue;
                ++seen;
                for (int o = 0; o + 12 <= 0x800; o += 4) if (OnGround((float*)(buf + o))) direct[o / 4]++;
                for (int o = 0; o < 0x400; o += 8) {
                    BYTE* q = *(BYTE**)(buf + o); BYTE b2[0x80];
                    if ((UINT64)q < 0x10000 || !ReadMem(q, b2, sizeof(b2))) continue;
                    for (int k = 0; k + 12 <= 0x80; k += 4) if (OnGround((float*)(b2 + k))) ind[o / 8][k / 4]++;
                }
            }
            Log("  vec +0x%x: %d elements, %d read", vo, (int)n, seen);
            for (int o = 0; o < 0x200; ++o) if (seen && direct[o] * 2 > seen) Log("    direct +0x%x: %d", o * 4, direct[o]);
            for (int o = 0; o < 0x80; ++o) for (int k = 0; k < 0x20; ++k) if (seen && ind[o][k] * 2 > seen) Log("    via +0x%x -> +0x%x: %d", o * 8, k * 4, ind[o][k]);
        }
    }
}

void LogDarkness() {
    static DWORD last = 0; DWORD now = GetTickCount();
    if (now - last < 20000) return;
    last = now;
    Log("DARK %g", *(float*)(gx::Game() + gx::F(0xe74)));
}
struct BldRaw { char name[64]; int id; float p, h; long long pr, hr; int lp, lh; };
static bool ReadBld(BYTE* b, BldRaw& o) {
    __try {
        BYTE* t = *(BYTE**)(b + 0x318); if (!t) return false;
        strncpy(o.name, (const char*)t, 63); o.name[63] = 0; o.id = *(int*)(t + 0x360);
        float* p = *(float**)(b + 0x10f8); float* h = *(float**)(b + 0x1060);
        o.p = p ? *p : -1; o.h = h ? *h : -1;
        o.pr = p ? (long long)((BYTE*)p - b) : 0; o.hr = h ? (long long)((BYTE*)h - b) : 0;
        o.lp = (int)((*(BYTE**)(b + 0x10d0) - *(BYTE**)(b + 0x10c8)) / 8); o.lh = (int)((*(BYTE**)(b + 0x1038) - *(BYTE**)(b + 0x1030)) / 8);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// raw look at the memory behind a load pointer and which fields of the building point near it
static void HexAround(const char* tag, BYTE* b, int off) {
    __try {
        BYTE* p = *(BYTE**)(b + off); if (!p) return;
        char line[700]; int n = 0;
        for (int i = -0x40; i < 0x60; i += 4) {
            n += snprintf(line + n, sizeof(line) - n, "%s%g", i == 0 ? " [" : " ", *(float*)(p + i));
            if (i == 0) n += snprintf(line + n, sizeof(line) - n, "]");
        }
        Log("RAW %s +0x%x -> %p:%s", tag, off, p, line);
        n = 0;
        for (int i = -0x40; i < 0x60; i += 4) n += snprintf(line + n, sizeof(line) - n, " %08x", *(unsigned*)(p + i));
        Log("RAWX %s +0x%x:%s", tag, off, line);
        for (int k = 0; k < 0x1400; k += 8) {
            BYTE* q = *(BYTE**)(b + k);
            if (q && q != p && q > p - 0x400 && q < p + 0x400) Log("RAWREF %s building+0x%x -> %p (target %+lld)", tag, k, q, (long long)(p - q));
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("RAW %s fault", tag); }
}
// the building's storage vector +0x970: records of 0xE0 bytes, capacity at +0x8c, resource code at +0x90
// resources a storage may hold: vector of 16-byte items at record+0 (item[0] = resource object); the power the code
// adds for a storage is max over its resources of res[code*32 + 0xd8], res[code*32 + 0xdc] (loop 0x119fc1)
static void SafeName(BYTE* r, char* out, int n) {
    __try {
        int k = 0;
        for (; k < n - 1; ++k) { char ch = (char)r[k]; if (ch < 32 || ch > 126) break; out[k] = ch; }
        out[k] = 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; }
}
static void StorageRes(const char* tag, BYTE* rec) {
    __try {
        int code = *(int*)(rec + 0x90);
        BYTE* v = *(BYTE**)(rec); BYTE* e = *(BYTE**)(rec + 8);
        for (BYTE* it = v; it && it < e && it < v + 16 * 12; it += 16) {
            BYTE* res = *(BYTE**)it; if (!res) continue;
            char nm[40]; SafeName(res, nm, sizeof(nm));
            char nm8[40]; SafeName(res + 8, nm8, sizeof(nm8));
            Log("RES %s storage code %d: res %p '%s'/'%s' d8 %g dc %g item+8 %g", tag, code, res, nm, nm8,
                *(float*)(res + code * 32 + 0xd8), *(float*)(res + code * 32 + 0xdc), *(float*)(it + 8));
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("RES %s fault", tag); }
}
static void StorageList(const char* tag, BYTE* b) {
    __try {
        BYTE* v = *(BYTE**)(b + 0x970); BYTE* e = *(BYTE**)(b + 0x978);
        char line[600]; int n = 0;
        for (BYTE* r = v; r && r < e && n < 560; r += 0xE0) n += snprintf(line + n, sizeof(line) - n, " [code %d cap %g]", *(int*)(r + 0x90), *(float*)(r + 0x8c));
        for (BYTE* r = v; r && r < e; r += 0xE0) StorageRes(tag, r);
        Log("STOR %s:%s", tag, n ? line : " none");
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("STOR %s fault", tag); }
}
static void DumpLoadNow() {
    BYTE** v = *(BYTE***)(gx::Game() + gx::F(0x11b08)); BYTE** e = *(BYTE***)(gx::Game() + gx::F(0x11b10));
    struct Agg { int id = 0, n = 0; float p = 0, h = 0, pmin = 1e9f, pmax = -1e9f, hmin = 1e9f, hmax = -1e9f; long long pr = 0, hr = 0; int lp = 0, lh = 0; };
    std::map<std::string, Agg> m;
    for (BYTE** it = v; it && it < e; ++it) {
        BldRaw r; if (!*it || !ReadBld(*it, r)) continue;
        Agg& a = m[r.name]; a.id = r.id; ++a.n; a.p += r.p; a.h += r.h; a.pr = r.pr; a.hr = r.hr;
        a.pmin = std::min(a.pmin, r.p); a.pmax = std::max(a.pmax, r.p); a.hmin = std::min(a.hmin, r.h); a.hmax = std::max(a.hmax, r.h);
        a.lp = r.lp; a.lh = r.lh;
        if (a.n == 1 && (r.id == 2 || r.id == 0x12 || r.id == 0x47)) { HexAround(r.name, *it, 0x10f8); HexAround(r.name, *it, 0x1060); }
        if (a.n == 1) StorageList(r.name, *it);
    }
    Log("LOAD globals: darkness exe+0x9d5d84 = %g, living x2 flag exe+0x9d54d4 = %d", *(float*)(gx::Game() + gx::F(0xe74)), *(int*)(gx::Game() + gx::F(0x5c4)));
    Log("LOAD dump: %d buildings, %d types (name id count | power +0x10f8 avg min max ptr-type | heat +0x1060 avg min max ptr-type | list sizes)", (int)(e - v), (int)m.size());
    for (auto& kv : m) {
        const Agg& a = kv.second;
        Log("LOAD %s id 0x%x n %d | P %.4g %.4g %.4g off %lld | H %.4g %.4g %.4g off %lld | lists %d %d", kv.first.c_str(), a.id, a.n,
            a.p / a.n, a.pmin, a.pmax, a.pr, a.h / a.n, a.hmin, a.hmax, a.hr, a.lp, a.lh);
    }
}
// Camera: the game keeps the view position at G+0xe3c and its target at G+0xe48 (two vec3, found by camfind:
// both equal the position handed to C3D_CAMERA::ViewSetPosition); the look-at follows from the angles. Moving the
// view = shifting both by the same vector. The look-at of the last frame tells where the view centre is.
bool LookAtNow(V3& out) { out = g_lastLook; return g_lastLook.x != 0 || g_lastLook.z != 0; }
// The game re-derives the view every frame from its own copies (writing G+0xe3c/0xe48 from the render thread was
// overwritten at once: the same move was logged 13 times without effect). So the move is queued and done on the game
// thread: every vec3 in G whose x/z equal the current look-at or view position is shifted (all copies at once).
// absolute target: the delta is taken on the game thread from the game's own view target G+0xe48 (the look-at seen
// in ViewSetLookAt is not refreshed every frame: after the player dragged the view, moves were made from a stale point)
static std::atomic<bool> g_camAbs{ false }; static float g_camGoalX = 0, g_camGoalZ = 0;
// The game refuses to demolish a house with people in: CanDemolish (exe 0x184960) is asked with r9b = 1 ("check the residents") from the demolition call
// at 0x1824fb (41 b1 01 = mov r9b, 1). With 0 the call takes the house at once and its relocation code moves the people into other houses (tested
// 2026-12-07: the resident of the demolished house had a new home). The byte is switched for the time of a delete run only (build 26898154).
bool SetDemolishResidents(bool force) {
    if (!gx::Supported()) return false;
    BYTE* a = gx::At(0x1824fb); static bool known = false;
    DWORD old = 0; if (!VirtualProtect(a, 3, PAGE_EXECUTE_READWRITE, &old)) return false;
    bool ok = false;
    if (a[0] == 0x41 && a[1] == 0xb1 && (a[2] == 1 || a[2] == 0)) { a[2] = force ? 0 : 1; ok = true; known = true; }
    VirtualProtect(a, 3, old, &old); FlushInstructionCache(GetCurrentProcess(), a, 3);
    Log("demolition of houses with people: %s%s", force ? "allowed" : "back to the game's rule", ok ? "" : " (code not as expected, left alone)");
    return ok;
}
// The people of a house leave the world with the game's own person removal, exe 0x877490(G, person, 0, 0, 0): it erases the person from the world's
// list (G+0x12760..0x12768, the code at 0x877685) and from the work / transport lists. The house's own resident list is emptied first (the call does not
// touch it, and the demolition call would walk dangling pointers). Then the house is empty and the demolition call takes it at once (build 26898154).
typedef UINT64 (*PersonRemove_t)(BYTE*, BYTE*, UINT64, UINT64, UINT64);
int KillResidents(uintptr_t bl) {
    if (!gx::Supported() || !bl) return 0;
    __try {
        BYTE* G = gx::Game(); BYTE** v = *(BYTE***)(G + gx::F(0x11b08)); BYTE** e = *(BYTE***)(G + gx::F(0x11b10)); bool inList = false;
        for (BYTE** it = v; it && it < e; ++it) if ((uintptr_t)*it == bl) { inList = true; break; }
        if (!inList) return 0;
        BYTE* b = (BYTE*)bl; BYTE* ty = *(BYTE**)(b + 0x318); if (!ty || *(int*)(ty + 0x368) != 2) return 0;
        BYTE** p0 = *(BYTE***)(b + 0xbc0); BYTE** p1 = *(BYTE***)(b + 0xbc8); if (!p0 || p1 <= p0 || (p1 - p0) > 5000) return 0;
        static BYTE* ps[5001]; int cnt = (int)(p1 - p0); for (int i = 0; i < cnt; ++i) ps[i] = p0[i];
        *(BYTE***)(b + 0xbc8) = p0;                                  // the house is empty
        int n = 0;
        for (int i = cnt - 1; i >= 0; --i) if (BYTE* p = ps[i]) { ((PersonRemove_t)(gx::At(0x877490)))(G, p, 0, 0, 0); ++n; }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// A demolished building goes at progress 0 (+0x604 counts down from 1 in ~7 s while the waste piles up): at 0 the game's loop takes it out of the list
// in the next frame (tested 2026-12-07: 0.09 s). Only for buildings the game has taken for demolition (+0xe04 == 1).
int FinishDemolition(uintptr_t bl) {
    if (!gx::Supported() || !bl) return 0;
    __try {
        BYTE* G = gx::Game(); BYTE** v = *(BYTE***)(G + gx::F(0x11b08)); BYTE** e = *(BYTE***)(G + gx::F(0x11b10)); bool inList = false;
        for (BYTE** it = v; it && it < e; ++it) if ((uintptr_t)*it == bl) { inList = true; break; }
        if (!inList) return -1;       // gone
        BYTE* b = (BYTE*)bl; if (*(int*)(b + 0xe04) != 1) return 0;
        *(float*)(b + 0x604) = 0.0f; return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
int GameSpeed() { return gx::Supported() ? *(int*)(gx::Game() + 0x5cc) : 0; }
void SetGameSpeed(int v) { if (gx::Supported() && v > 0) { *(int*)(gx::Game() + 0x5cc) = v; Log("game speed set to %d by the mod", v); } }      // the game's own speed int (0 paused, 1 normal, 2, 3 faster): houses with people go faster
bool GamePaused() { return gx::Supported() && *(int*)(gx::Game() + 0x5cc) == 0; }
// Achievement flags of the game (build 26898154; exe 0x357481 picks the status text 61000..61004 from them):
// G+0xd458 eligible at all, G+0xd499 cheats used, G+0xd49a settings changed (set by exe 0x355dd0, the apply of the game
// parameters window, when an edited value differs from the current one). -1: unknown build.
int AchievementFlags() {
    if (!gx::Supported() || !gx::NewBuild()) return -1;
    gx::InstallApplySettingsLog();
    const BYTE* g = gx::Game(); return (g[0xd458] ? 1 : 0) | (g[0xd499] ? 2 : 0) | (g[0xd49a] ? 4 : 0);
}
// clears the game's "parameters changed" mark (user 2026-12-11: achievements with the mod); the next save keeps it off
bool ClearSettingsChanged() {
    if (AchievementFlags() < 0) return false;
    gx::Game()[0xd49a] = 0; Log("achievements: the 'game parameters changed' mark cleared by the player"); return true;
}
void TogglePause() { strcpy_s(g_fakeBtn, "TOGGLE_PAUSE"); g_fakeLeft = 1; Log("pause toggled by the mod (was %s)", GamePaused() ? "paused" : "running"); }
void MoveCameraTo(float x, float z) {
    if (!gx::Supported()) return;
    g_camGoalX = x; g_camGoalZ = z; g_camAbs = true; g_camMove = true;
}
static bool g_camEyeOnly = false;
void MoveCamera(float dx, float dy, float dz) {
    if (!gx::Supported()) return;
    g_camEyeOnly = false; g_camDelta = { dx, dy, dz }; g_camMove = true;
}
void MoveEye(float dx, float dy, float dz) {   // test: only the eye moves (the look-at stays) - a tilted view
    if (!gx::Supported()) return;
    g_camEyeOnly = true; g_camDelta = { dx, dy, dz }; g_camMove = true;
}
static void CamMoveNow() {
    BYTE* G = gx::Game(); V3 d = g_camDelta;
    V3 L = *(V3*)(G + gx::F(0xe48)), P = *(V3*)(G + gx::F(0xe3c));     // where the view is now
    if (g_camAbs.exchange(false)) d = { g_camGoalX - L.x, 0, g_camGoalZ - L.z };   // (unused now: G+0xe48 is the eye, not the centre)
    std::vector<int> hit;
    for (int o = 0; o < 0x30000; o += 4) {
        float f[3]; if (!ReadMem(G + o, f, 12)) continue;
        bool m = (fabsf(f[0] - L.x) < 0.5f && fabsf(f[2] - L.z) < 0.5f) || (!g_camEyeOnly && fabsf(f[0] - P.x) < 0.5f && fabsf(f[2] - P.z) < 0.5f);
        if (m && fabsf(f[1]) < 5000) hit.push_back(o);
    }
    for (int o : hit) { V3* p = (V3*)(G + o); p->x += d.x; p->y += d.y; p->z += d.z; }
    // the next press before a new frame would move again from the old point: keep the last look-at in step
    g_lastLook.x += d.x; g_lastLook.z += d.z; g_lastPos.x += d.x; g_lastPos.z += d.z;
    Log("camera: view target was %.0f %.0f, now %.0f %.0f", L.x, L.z, ((V3*)(G + gx::F(0xe48)))->x, ((V3*)(G + gx::F(0xe48)))->z);
    std::string offs; char b[16]; for (int o : hit) { snprintf(b, sizeof(b), " 0x%x", o); offs += b; }
    Log("camera moved by %.0f %.0f %.0f, copies:%s", d.x, d.y, d.z, offs.c_str());
}
void DebugCamFind() {
    BYTE* G = gx::Game();
    Log("camfind: look-at %.2f %.2f %.2f, position %.2f %.2f %.2f", g_lastLook.x, g_lastLook.y, g_lastLook.z, g_lastPos.x, g_lastPos.y, g_lastPos.z);
    int hits = 0;
    for (int o = 0; o < 0x30000 && hits < 40; o += 4) {
        float f[3]; if (!ReadMem(G + o, f, 12)) continue;
        bool look = fabsf(f[0] - g_lastLook.x) < 0.5f && fabsf(f[2] - g_lastLook.z) < 0.5f;
        bool pos = fabsf(f[0] - g_lastPos.x) < 0.5f && fabsf(f[2] - g_lastPos.z) < 0.5f;
        if (look || pos) { Log("camfind: G+0x%x = %.2f %.2f %.2f (%s)", o, f[0], f[1], f[2], look ? "look-at" : "position"); ++hits; }
    }
    Log("camfind: %d hits", hits);
    for (int o = 0xdc0; o < 0xf00; o += 0x20) { float f[8]; if (ReadMem(G + o, f, 32)) Log("camfind: G+0x%03x: %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f", o, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]); }
}
void SetLookOffset(bool on, float dx, float dy, float dz) { g_lookOn = on; g_lookDx = dx; g_lookDy = dy; g_lookDz = dz; }
void SetStraightLines(bool on) { gx::g_straightLines = on; Log("straight lines %d", (int)on); }
void SetPathSnapMode(int m) { gx::g_pathSnapMode = m; Log("footpath snap mode %d", m); }
void DebugSetTool(const char* name) { strncpy(g_dbgTool, name, sizeof(g_dbgTool) - 1); g_dbgToolSet = true; }
void InstallPathLogging() { gx::InstallPathLogging(); }

static IatHook g_hooks[] = {
    { "?ViewSetPosition@C3D_CAMERA@@QEAAXVC3DVECTOR3@@@Z", h_ViewSetPosition, (void**)&o_ViewSetPosition },
    { "?ViewSetLookAt@C3D_CAMERA@@QEAAXVC3DVECTOR3@@@Z", h_ViewSetLookAt, (void**)&o_ViewSetLookAt },
    { "?CollisionTerrainHeightOverPoint@C3D_TERRAIN@@QEAAMVC3DVECTOR3@@@Z", h_TerrHeight, (void**)&o_TerrHeight },
    { "?CollisionRay@C3D_TERRAIN@@QEAA_NVC3DVECTOR3@@0PEAV2@_N2M@Z", h_TerrRay, (void**)&o_TerrRay },
    { "?GetMouseLeftPress@C3D_INPUT@@QEAA_NXZ", h_LPress, (void**)&o_LPress },
    { "?GetMouseLeftDown@C3D_INPUT@@QEAA_NXZ", h_LDown, (void**)&o_LDown },
    { "?GetMouseLeftPressAOff@C3D_INPUT@@QEAA_NXZ", h_LPressA, (void**)&o_LPressA },
    { "?GetMouseRightPress@C3D_INPUT@@QEAA_NXZ", h_RPress, (void**)&o_RPress },
    { "?GetMouseRightDown@C3D_INPUT@@QEAA_NXZ", h_RDown, (void**)&o_RDown },
    { "?GetMouseRightPressAOff@C3D_INPUT@@QEAA_NXZ", h_RPressA, (void**)&o_RPressA },
    { "?GetMouseMiddleDown@C3D_INPUT@@QEAA_NXZ", h_MDown, (void**)&o_MDown },
    { "?CommonInterfaceGetButtonDown@C3D_INPUT@@QEAA_NPEAD@Z", h_BtnDown, (void**)&o_BtnDown },
    { "?CommonInterfaceGetButtonPress@C3D_INPUT@@QEAA_NPEAD@Z", h_BtnPress, (void**)&o_BtnPress },
    { "?CommonInterfaceGetButtonPressed@C3D_INPUT@@QEAAH_N000@Z", h_BtnPressed, (void**)&o_BtnPressed },
    { "?RefreshData@C3D_INPUT@@QEAAXPEAUHWND__@@PEAVC3D_TIMER@@@Z", h_InRefresh, (void**)&o_InRefresh },
    { "?GetKeyDown@C3D_INPUT@@QEAA_NH@Z", h_KeyDown, (void**)&o_KeyDown },
    { "?GetKeyPress@C3D_INPUT@@QEAA_NH@Z", h_KeyPress, (void**)&o_KeyPress },
    { "?GetMouseSolid@C3D_INPUT@@QEAA?AVC3DVECTOR3@@XZ", h_MouseSolid, (void**)&o_MouseSolid },
    { "?GetMouseSolidWithInvZoom@C3D_INPUT@@QEAA?AVC3DVECTOR3@@XZ", h_MouseSolidInv, (void**)&o_MouseSolidInv },
    { "?CommonInterfaceGetAxisValue@C3D_INPUT@@QEAAMPEADPEAHMM@Z", h_AxisValue, (void**)&o_AxisValue },
    { "?EditToHeight@C3D_TERRAIN@@QEAAXVC3DVECTOR3@@0MMM_N@Z", h_EditToHeight, (void**)&o_EditToHeight },
    { "?EditorSetCursorSingle@C3D_BUILDING@@QEAAXHVC3DVECTOR3@@M_NM1@Z", h_SetCursorSingle, (void**)&o_SetCursorSingle },
    { "?GetRotationStepFromRotation@C3D_BUILDING@@QEAAHM@Z", h_RotStep, (void**)&o_RotStep },
    { "?GetRotationStepMatrix@C3D_BUILDING@@QEAA?AVC3DMATRIX@@H@Z", h_RotMat, (void**)&o_RotMat },
    { "?GetTypeIndex@C3D_BUILDING@@QEAAHPEAD@Z", h_TypeIdx, (void**)&o_TypeIdx },
    { "?GetTypeIndexNoLog@C3D_BUILDING@@QEAAHPEAD@Z", h_TypeIdxNoLog, (void**)&o_TypeIdxNoLog },
    { "?GetType@C3D_BUILDING@@QEAAPEAUTYPE@1@PEAD_N@Z", h_TypeByName, (void**)&o_TypeByName },
    { "?GetType@C3D_BUILDING@@QEAAPEAUTYPE@1@H@Z", h_TypeByIdx, (void**)&o_TypeByIdx },
    { "?AddCursorBuildings@C3D_BUILDING@@QEAAXXZ", h_AddCursor, (void**)&o_AddCursor },
    { "?EditorClearCursor@C3D_BUILDING@@QEAAXXZ", h_ClearCursor, (void**)&o_ClearCursor },
    { "?EditLevel@C3D_TERRAIN@@QEAAXVC3DVECTOR3@@MMM_N@Z", h_EdLevel, (void**)&o_EdLevel },
    { "?EditSmooth@C3D_TERRAIN@@QEAAXVC3DVECTOR3@@MMM_N@Z", h_EdSmooth, (void**)&o_EdSmooth },
    { "?EditRaiseLower@C3D_TERRAIN@@QEAAXVC3DVECTOR3@@MMMM_N@Z", h_EdRL, (void**)&o_EdRL },
    { "?EditRaiseLowerAngleLimit@C3D_TERRAIN@@QEAAXVC3DVECTOR3@@MMMM_NM@Z", h_EdRLA, (void**)&o_EdRLA },
    { "?EditRaiseLowerAngleLimitGetCost@C3D_TERRAIN@@QEAAMVC3DVECTOR3@@MMMM_N@Z", h_EdRLC, (void**)&o_EdRLC },
    { "?EditSmoothWithLimits@C3D_TERRAIN@@QEAAXVC3DVECTOR3@@MMMMMMMMM@Z", h_EdSWL, (void**)&o_EdSWL },
    { "?RegenerateCollisionDataSoviet@C3D_TERRAIN@@QEAAXXZ", h_RegenColl, (void**)&o_RegenColl },
    { "?RegenerateCollisionNormalDataSoviet@C3D_TERRAIN@@QEAAXXZ", h_RegenNorm, (void**)&o_RegenNorm },
    { "?GetMouseRelative@C3D_INPUT@@QEAA?AVC3DVECTOR3@@XZ", h_MouseRel, (void**)&o_MouseRel },
    { "?RenderSelection@C3D_BUILDING@@QEAAXXZ", h_BldRenderSel, (void**)&o_BldRenderSel },
    { "?Refresh@C3D_PATH@@QEAAXPEAVC3D_CAMERA@@PEAUENDNODEVISIBLE_LIST@@IMM@Z", h_PathRefresh, (void**)&o_PathRefresh },
    { "?Refresh@C3D_FOREST@@QEAAXPEAVC3D_CAMERA@@PEAUENDNODEVISIBLE_LIST@@IMH_N@Z", h_ForestRefresh, (void**)&o_ForestRefresh },
    { "?Refresh@C3D_GRASS@@QEAAXPEAUENDNODEVISIBLE_LIST@@IPEAVC3D_CAMERA@@M@Z", h_GrassRefresh, (void**)&o_GrassRefresh },
    { "?GetString@C3D_LANGUAGE@@QEAAPEA_WH@Z", h_GetStr, (void**)&o_GetStr },
};

void InstallIatHooks() {
    BYTE* base = (BYTE*)GetModuleHandleW(nullptr);
    auto* dos = (IMAGE_DOS_HEADER*)base;
    auto* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return;
    int done = 0;
    for (auto* imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); imp->Name; ++imp) {
        const char* dll = (const char*)(base + imp->Name);
        if (_stricmp(dll, "C3DDLL64.dll") != 0 && _stricmp(dll, "C3DDLL.dll") != 0) continue;
        auto* names = (IMAGE_THUNK_DATA*)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto* funcs = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++funcs) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            const char* nm = ((IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData))->Name;
            for (auto& h : g_hooks) {
                if (*h.orig || strcmp(nm, h.name) != 0) continue;
                DWORD old;
                if (VirtualProtect(&funcs->u1.Function, sizeof(void*), PAGE_READWRITE, &old)) {
                    *h.orig = (void*)funcs->u1.Function;
                    funcs->u1.Function = (ULONGLONG)h.hook;
                    VirtualProtect(&funcs->u1.Function, sizeof(void*), old, &old);
                    ++done;
                }
            }
        }
    }
    Log("IAT hooks installed: %d of %d", done, (int)(sizeof(g_hooks) / sizeof(g_hooks[0])));
    for (auto& h : g_hooks) if (!*h.orig) Log("  missing import: %s", h.name);
}

static M4 Mul(const M4& a, const M4& b) {
    M4 r{};
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j)
        r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + a.m[i][3] * b.m[3][j];
    return r;
}
static bool Invert(const M4& in, M4& out) {
    double a[4][8];
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) { a[i][j] = in.m[i][j]; a[i][j + 4] = (i == j); }
    for (int c = 0; c < 4; ++c) {
        int p = c;
        for (int r = c + 1; r < 4; ++r) if (fabs(a[r][c]) > fabs(a[p][c])) p = r;
        if (fabs(a[p][c]) < 1e-12) return false;
        if (p != c) for (int j = 0; j < 8; ++j) { double t = a[c][j]; a[c][j] = a[p][j]; a[p][j] = t; }
        double d = a[c][c];
        for (int j = 0; j < 8; ++j) a[c][j] /= d;
        for (int r = 0; r < 4; ++r) if (r != c) {
            double f = a[r][c];
            if (f != 0) for (int j = 0; j < 8; ++j) a[r][j] -= f * a[c][j];
        }
    }
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) out.m[i][j] = (float)a[i][j + 4];
    return true;
}

void BeginFrame() {
    if (g_abActive) { if (g_abMode) DIAG_GUARD("script.tick", ScriptTick()); else DIAG_GUARD("autobuild.tick", AutoTick()); }
    { static DWORD last = 0; static int n = 0; static char prev[200] = ""; DWORD now = GetTickCount();
      if (now - last > 2000 && n < 150) { last = now;
        int a = g_nRotStep.exchange(0), b = g_nRotMat.exchange(0), c = g_nTypeIdx.exchange(0), d = g_nTypeName.exchange(0), e = g_nTypeByIdx.exchange(0);
        char key[200]; snprintf(key, sizeof(key), "rot %.4f step %d/%d type %d '%s' act %d%d%d%d%d", g_lastRot.load(), g_lastStepFromRot.load(), g_lastStep.load(), g_lastTypeIdx.load(), g_lastTypeName, a > 0, b > 0, c > 0, d > 0, e > 0);
        if (strcmp(key, prev) != 0) { ++n; strcpy(prev, key); Log("DIAG %s | calls rotStep %d rotMat %d typeIdx %d typeName %d typeByIdx %d", key, a, b, c, d, e); } } }
    g_matOk = false;
    if (!g_camera) return;
    if (!f_ViewGetMatrix) {
        HMODULE c3d = EngineModule();
        if (!c3d) return;
        f_ViewGetMatrix = (CamMat_t)GetProcAddress(c3d, "?ViewGetMatrix@C3D_CAMERA@@QEAA?AVC3DMATRIX@@XZ");
        f_ProjGetMatrix = (CamMat_t)GetProcAddress(c3d, "?ProjGetMatrix@C3D_CAMERA@@QEAA?AVC3DMATRIX@@XZ");
        Log("ViewGetMatrix=%p ProjGetMatrix=%p", f_ViewGetMatrix, f_ProjGetMatrix);
    }
    if (!f_ViewGetMatrix || !f_ProjGetMatrix) return;
    // C3DMATRIX is returned by value through a hidden pointer; oversize the buffers to be safe.
    alignas(16) float vbuf[64] = {}, pbuf[64] = {};
    f_ViewGetMatrix(g_camera, vbuf);
    f_ProjGetMatrix(g_camera, pbuf);
    M4 v, p;
    memcpy(&v, vbuf, sizeof(M4));
    memcpy(&p, pbuf, sizeof(M4));
    g_viewProj = Mul(v, p);     // D3D row-vector convention: clip = world * View * Proj
    g_matOk = Invert(g_viewProj, g_invViewProj);
    static bool logged = false;
    if (!logged && g_terrain && p.m[0][0] != 0) {
        logged = true;
        Log("view row3: %.2f %.2f %.2f %.2f | proj diag: %.3f %.3f %.3f %.3f",
            v.m[3][0], v.m[3][1], v.m[3][2], v.m[3][3], p.m[0][0], p.m[1][1], p.m[2][2], p.m[3][3]);
    }
}

bool CameraSeen() { return g_camera != nullptr; }
bool Ready() { return g_camera && g_terrain && o_TerrHeight && g_matOk; }

static bool Transform(const M4& m, float x, float y, float z, float& ox, float& oy, float& oz, float& ow) {
    ox = x * m.m[0][0] + y * m.m[1][0] + z * m.m[2][0] + m.m[3][0];
    oy = x * m.m[0][1] + y * m.m[1][1] + z * m.m[2][1] + m.m[3][1];
    oz = x * m.m[0][2] + y * m.m[1][2] + z * m.m[2][2] + m.m[3][2];
    ow = x * m.m[0][3] + y * m.m[1][3] + z * m.m[2][3] + m.m[3][3];
    return true;
}

bool WorldToScreen(const V3& w, float sw, float sh, float& sx, float& sy) {
    if (!g_matOk) return false;
    float x, y, z, ww;
    Transform(g_viewProj, w.x, w.y, w.z, x, y, z, ww);
    if (ww < 0.05f) return false;
    sx = (x / ww * 0.5f + 0.5f) * sw;
    sy = (1.0f - (y / ww * 0.5f + 0.5f)) * sh;
    return true;
}

float TerrainHeight(float x, float z) {
    if (!g_terrain || !o_TerrHeight) return 0;
    V3 p{ x, 0, z };
    float h = o_TerrHeight(g_terrain, &p);
    return (h == h && fabs(h) < 1e6f) ? h : 0;
}

bool ScreenToTerrain(float sx, float sy, float sw, float sh, V3& out) {
    if (!Ready()) return false;
    float nx = sx / sw * 2 - 1, ny = 1 - sy / sh * 2;
    float x0, y0, z0, w0, x1, y1, z1, w1;
    Transform(g_invViewProj, nx, ny, 0.0f, x0, y0, z0, w0);
    Transform(g_invViewProj, nx, ny, 1.0f, x1, y1, z1, w1);
    if (fabs(w0) < 1e-9f || fabs(w1) < 1e-9f) return false;
    V3 o{ x0 / w0, y0 / w0, z0 / w0 }, e{ x1 / w1, y1 / w1, z1 / w1 };
    V3 d{ e.x - o.x, e.y - o.y, e.z - o.z };
    float len = sqrtf(d.x * d.x + d.y * d.y + d.z * d.z);
    if (len < 1e-3f) return false;
    d.x /= len; d.y /= len; d.z /= len;
    // March along the ray until it goes under the terrain, then bisect.
    float maxT = len < 60000 ? len : 60000;
    float t = 0, prev = 0;
    while (t < maxT) {
        float step = t * 0.02f; if (step < 2) step = 2;
        prev = t; t += step;
        V3 p{ o.x + d.x * t, o.y + d.y * t, o.z + d.z * t };
        if (p.y <= TerrainHeight(p.x, p.z)) {
            float lo = prev, hi = t;
            for (int i = 0; i < 20; ++i) {
                float mid = (lo + hi) * 0.5f;
                V3 q{ o.x + d.x * mid, o.y + d.y * mid, o.z + d.z * mid };
                if (q.y <= TerrainHeight(q.x, q.z)) hi = mid; else lo = mid;
            }
            out = { o.x + d.x * hi, 0, o.z + d.z * hi };
            out.y = TerrainHeight(out.x, out.z);
            return true;
        }
    }
    return false;
}

// Air pollution: the game keeps a grid of 200 m cells (allocated at 0x4d5470, loaded from pollution.bin at 0x4d5da0):
// pointer exe+0x9e6fb8, map size x/z floats at +0x9e6fc0/+0x9e6fc4, cells along x / z ints at +0x9e6fc8/+0x9e6fcc.
// Cell i = row * nx + col, row along world X, col along world Z, cell centre = index * 200 - size / 2 + 100.
// 12 bytes per cell: two floats, then two flag bytes (cell outside the map's inner bounds).
void LogPollutionGrid() {
    if (!gx::Supported()) return;
    BYTE* B = gx::Base();
    __try {
        BYTE* grid = *(BYTE**)(gx::Game() + gx::F(0x120a8));
        int nx = *(int*)(gx::Game() + gx::F(0x120b8)), nz = *(int*)(gx::Game() + gx::F(0x120bc));
        float sx = *(float*)(gx::Game() + gx::F(0x120b0)), sz = *(float*)(gx::Game() + gx::F(0x120b4));
        if (!grid) { Log("pollution grid: none"); return; }
        float ma = 0, mb = 0; int na = 0, nb = 0, ia = -1;
        for (int i = 0; i < nx * nz; ++i) {
            const float* c = (const float*)(grid + (size_t)i * 12);
            if (c[0] > 0) { ++na; if (c[0] > ma) { ma = c[0]; ia = i; } }
            if (c[1] > 0) { ++nb; mb = std::max(mb, c[1]); }
        }
        Log("pollution grid: %d x %d cells over %.0f x %.0f m; float0 >0 in %d cells (max %.4f at row %d col %d), float1 >0 in %d (max %.4f)",
            nx, nz, sx, sz, na, ma, ia >= 0 ? ia / nx : -1, ia >= 0 ? ia % nx : -1, nb, mb);
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("pollution grid: read failed"); }
}
bool PollutionAt(float x, float z, float& a, float& b) {
    a = b = 0;
    if (!gx::Supported()) return false;
    BYTE* B = gx::Base();
    __try {
        BYTE* grid = *(BYTE**)(gx::Game() + gx::F(0x120a8));
        float sx = *(float*)(gx::Game() + gx::F(0x120b0)), sz = *(float*)(gx::Game() + gx::F(0x120b4));
        int nx = *(int*)(gx::Game() + gx::F(0x120b8)), nz = *(int*)(gx::Game() + gx::F(0x120bc));
        if (!grid || nx <= 0 || nz <= 0) return false;
        int row = (int)floorf((x + sx / 2) / 200.0f), col = (int)floorf((z + sz / 2) / 200.0f);
        if (row < 0 || col < 0 || row >= nz || col >= nx) return false;
        const float* c = (const float*)(grid + (size_t)(row * nx + col) * 12);
        a = c[0]; b = c[1];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// test (arcone): the built pieces that start or end at (sx, sz) - how far their curve points are from the circle (cx, cz, R)
void ArcShapeReport(int mo, float sx, float sz, float cx, float cz, float R, int tag) {
    BYTE* m = *(BYTE**)(gx::Game() + gx::F(mo)); int found = 0;
    for (int lo : { 0x260, 0x278, 0x298, 0x2b0, 0x2d0 }) {
        BYTE* v[2] = {};
        if (!m || !ReadMem(m + lo, v, 16) || !v[0] || v[1] <= v[0] || v[1] - v[0] > 8 * 20000) continue;
        for (BYTE* it = v[0]; it < v[1]; it += 8) {
            BYTE* e; if (!ReadMem(it, &e, 8) || !e) continue;
            std::vector<V3> P; if (!ReadPiece(e, P) || P.size() < 2) continue;
            if (hypotf(P.front().x - sx, P.front().z - sz) > 3 && hypotf(P.back().x - sx, P.back().z - sz) > 3) continue;
            float dev = 0, len = 0; for (size_t i = 0; i < P.size(); ++i) { dev = std::max(dev, fabsf(hypotf(P[i].x - cx, P[i].z - cz) - R)); if (i) len += hypotf(P[i].x - P[i - 1].x, P[i].z - P[i - 1].z); }
            if (len > 61 || dev < 1) Log("arcone %d (list +0x%x): piece %d points, length %.1f m, farthest from the circle %.2f m, from %.0f %.0f to %.0f %.0f", tag, lo, (int)P.size(), len, dev, P.front().x, P.front().z, P.back().x, P.back().z);
            ++found;
        }
    }
    if (!found) Log("arcone %d: no built piece at %.0f %.0f", tag, sx, sz);
}
} // namespace eng

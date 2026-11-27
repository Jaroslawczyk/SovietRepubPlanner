// Diagnostics: see diag.h.
#include "common.h"
#include <mutex>
#include <map>
#include <string>
#include <vector>
#include <algorithm>
#include <cstdio>
#include <cstdarg>
#include <cstring>

namespace diag {

static std::mutex g_mx;
static std::map<std::string, Stat*>* g_stats = nullptr;   // never freed: hooks may still run during exit
static long long g_freq = 0;
static DWORD g_startTick = 0;

static thread_local const char* t_crumbs[32];
static thread_local int t_depth = 0;
static thread_local Stat* t_guard = nullptr;       // innermost guard on this thread

static long long NowUs() {
    LARGE_INTEGER c; QueryPerformanceCounter(&c);
    if (!g_freq) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); g_freq = f.QuadPart; }
    return c.QuadPart * 1000000 / g_freq;
}

Stat* Get(const char* name) {
    std::lock_guard<std::mutex> l(g_mx);
    if (!g_stats) g_stats = new std::map<std::string, Stat*>();
    auto it = g_stats->find(name);
    if (it != g_stats->end()) return it->second;
    Stat* s = new Stat(); s->name = _strdup(name);
    (*g_stats)[name] = s;
    return s;
}

static void Push(const char* n) { if (t_depth < 32) t_crumbs[t_depth] = n; ++t_depth; }
static void Pop() { if (t_depth > 0) --t_depth; }

static void Record(Stat* s, long long us) {
    ++s->calls; s->totalUs += us;
    long long m = s->maxUs.load();
    while (us > m && !s->maxUs.compare_exchange_weak(m, us)) {}
}

Scope::Scope(Stat* st) : s(st), t0(NowUs()) { Push(st->name); }
Scope::~Scope() { Pop(); Record(s, NowUs() - t0); }

static std::string Crumbs() {
    std::string r;
    for (int i = 0; i < t_depth && i < 32; ++i) { if (i) r += " > "; r += t_crumbs[i]; }
    return r.empty() ? "-" : r;
}

static void AddrName(void* a, char* out, size_t n) {
    HMODULE mod = nullptr; char nm[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)a, &mod) && mod) {
        GetModuleFileNameA(mod, nm, MAX_PATH);
        const char* b = strrchr(nm, '\\');
        snprintf(out, n, "%s+0x%llx", b ? b + 1 : nm, (unsigned long long)((BYTE*)a - (BYTE*)mod));
    } else snprintf(out, n, "%p", a);
}

static const char* CodeName(DWORD c) {
    switch (c) {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer divide by zero";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "array bounds";
    case EXCEPTION_PRIV_INSTRUCTION: return "privileged instruction";
    case EXCEPTION_IN_PAGE_ERROR: return "in-page error";
    case 0xE06D7363: return "C++ exception";
    case 0xC0000409: return "stack buffer overrun / fail-fast";
    default: return "exception";
    }
}

static void LogException(const char* where, EXCEPTION_POINTERS* ep) {
    auto* er = ep->ExceptionRecord;
    char at[200]; AddrName(er->ExceptionAddress, at, sizeof(at));
    const char* rw = "";
    void* target = nullptr;
    if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters > 1) {
        rw = er->ExceptionInformation[0] == 0 ? " reading" : er->ExceptionInformation[0] == 1 ? " writing" : " executing";
        target = (void*)er->ExceptionInformation[1];
    }
    Log("FAULT [%s] %s (%08lx)%s %p at %s, thread %lu, running: %s", where, CodeName(er->ExceptionCode), er->ExceptionCode, rw, target, at,
        GetCurrentThreadId(), Crumbs().c_str());
    void* frames[24]; USHORT n = RtlCaptureStackBackTrace(0, 24, frames, nullptr);
    std::string st;
    for (USHORT i = 0; i < n; ++i) { char b[200]; AddrName(frames[i], b, sizeof(b)); if (strstr(b, "ntdll") || strstr(b, "KERNELBASE")) continue; st += " "; st += b; }
    Log("FAULT [%s] stack:%s", where, st.c_str());
}

static int Filter(EXCEPTION_POINTERS* ep, Stat* s) {
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_STACK_OVERFLOW) return EXCEPTION_CONTINUE_SEARCH;   // cannot recover safely
    long long f = s->fails.load();
    if (f < 10 || f % 100 == 0) LogException(s->name, ep);
    char at[120]; AddrName(ep->ExceptionRecord->ExceptionAddress, at, sizeof(at));
    snprintf(s->lastFail, sizeof(s->lastFail), "%s at %s", CodeName(ep->ExceptionRecord->ExceptionCode), at);
    return EXCEPTION_EXECUTE_HANDLER;
}

static void OnFail(Stat* s) {
    long long f = ++s->fails;
    s->lastFailTick = GetTickCount();
    if (f == 30) { s->disabled = true; Log("DIAG: '%s' failed 30 times - switched off for this session (last: %s)", s->name, s->lastFail); DumpNow("guard switched off"); }
}

static thread_local bool t_cppFailed = false;
void CppFailure(const char* what) {
    t_cppFailed = true;
    Stat* s = t_guard;
    const char* n = s ? s->name : "?";
    if (s) snprintf(s->lastFail, sizeof(s->lastFail), "C++: %s", what);
    if (!s || s->fails < 10) Log("EXCEPTION [%s] C++: %s, running: %s", n, what, Crumbs().c_str());
}

bool RunGuarded(Stat* s, void (*fn)(void*), void* ctx) {
    int depth = t_depth; Stat* outer = t_guard;
    t_guard = s; t_cppFailed = false;
    Push(s->name);
    long long t0 = NowUs();
    bool ok = true;
    __try { fn(ctx); }
    __except (Filter(GetExceptionInformation(), s)) { ok = false; }
    if (t_cppFailed) ok = false;
    t_depth = depth;            // a fault skipped the Scope destructors in between
    t_guard = outer; t_cppFailed = false;
    Record(s, NowUs() - t0);
    if (ok) ++s->okCount; else OnFail(s);
    return ok;
}

void Count(const char* name, bool ok) {
    Stat* s = Get(name);
    ++s->calls;
    if (ok) ++s->okCount; else { ++s->fails; s->lastFailTick = GetTickCount(); }
}

void Fail(const char* name, const char* fmt, ...) {
    Stat* s = Get(name);
    ++s->calls; ++s->fails; s->lastFailTick = GetTickCount();
    va_list a; va_start(a, fmt); vsnprintf(s->lastFail, sizeof(s->lastFail), fmt, a); va_end(a);
    if (s->fails <= 10) Log("FAIL [%s] %s, running: %s", name, s->lastFail, Crumbs().c_str());
}

void DumpNow(const char* reason, bool logLine) {
    std::vector<Stat*> v;
    { std::lock_guard<std::mutex> l(g_mx); if (!g_stats) return; for (auto& p : *g_stats) v.push_back(p.second); }
    DWORD now = GetTickCount();
    FILE* f = _wfopen((GameDir() + L"DistrictPlanner.metrics.txt").c_str(), L"w");
    if (f) {
        fprintf(f, "DistrictPlanner metrics (%s), uptime %lu s\n", reason, (now - g_startTick) / 1000);
        fprintf(f, "%-36s %10s %8s %6s %10s %10s %10s  %s\n", "name", "calls", "ok", "fails", "avg ms", "max ms", "total s", "last failure");
        for (Stat* s : v) {
            long long c = s->calls, us = s->totalUs;
            char last[220] = "";
            if (s->fails) snprintf(last, sizeof(last), "%lu s ago: %s", (now - s->lastFailTick) / 1000, s->lastFail);
            fprintf(f, "%-36s %10lld %8lld %6lld %10.3f %10.3f %10.2f  %s%s\n", s->name, c, s->okCount.load(), s->fails.load(),
                    c ? us / 1000.0 / c : 0.0, s->maxUs / 1000.0, us / 1e6, s->disabled ? "[OFF] " : "", last);
        }
        fclose(f);
    }
    if (!logLine) return;
    std::string bad;
    for (Stat* s : v) if (s->fails) { char b[260]; snprintf(b, sizeof(b), " %s=%lld/%lld", s->name, s->fails.load(), s->calls.load()); bad += b; }
    Log("METRICS (%s): %zu counters, failures:%s", reason, v.size(), bad.empty() ? " none" : bad.c_str());
}

void Tick() {
    static std::atomic<DWORD> last{ 0 }, lastLog{ 0 };
    DWORD now = GetTickCount(), l = last.load();
    if (now - l < 30000 || !last.compare_exchange_strong(l, now)) return;
    bool log = now - lastLog.load() > 300000;      // table to the file every 30 s, a line in the log every 5 minutes
    if (log) lastLog = now;
    DumpNow("periodic", log);
}

static LPTOP_LEVEL_EXCEPTION_FILTER g_prevFilter = nullptr;
static LONG WINAPI Unhandled(EXCEPTION_POINTERS* ep) {
    LogException("UNHANDLED - game crash", ep);
    DumpNow("crash");
    return g_prevFilter ? g_prevFilter(ep) : EXCEPTION_CONTINUE_SEARCH;
}

// First-chance faults inside this DLL are logged even when someone above catches them.
static HMODULE g_self = nullptr;
static LONG CALLBACK Vectored(EXCEPTION_POINTERS* ep) {
    DWORD c = ep->ExceptionRecord->ExceptionCode;
    if (c != EXCEPTION_ACCESS_VIOLATION && c != EXCEPTION_INT_DIVIDE_BY_ZERO && c != EXCEPTION_ILLEGAL_INSTRUCTION && c != EXCEPTION_STACK_OVERFLOW)
        return EXCEPTION_CONTINUE_SEARCH;
    HMODULE m = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)ep->ExceptionRecord->ExceptionAddress, &m);
    static std::atomic<int> n{ 0 };
    if (m == g_self && n++ < 20) LogException("first chance in mod code", ep);
    return EXCEPTION_CONTINUE_SEARCH;
}

void Install() {
    g_startTick = GetTickCount();
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&Install, &g_self);
    g_prevFilter = SetUnhandledExceptionFilter(Unhandled);
    AddVectoredExceptionHandler(0, Vectored);
    Log("diag: crash handlers installed");
}

}   // namespace diag

// ImGui asserts go to the log instead of aborting the game (see imgui_assert.h, force-included by build.bat)
extern "C" void DiagImAssert(const char* expr, const char* file, int line) {
    static std::atomic<int> n{ 0 };
    const char* b = strrchr(file, '\\');
    if (n++ < 30) Log("IMGUI ASSERT %s at %s:%d, running: %s", expr, b ? b + 1 : file, line, diag::Crumbs().c_str());
    diag::Count("imgui.assert", false);
}

#pragma once
// Diagnostics: guarded calls (SEH + C++ exceptions), breadcrumbs of what was running, and metrics.
//   DIAG_SCOPE("name")            - counts calls and time of the enclosing block, puts "name" on the breadcrumb stack
//   diag::Guard("name", [&]{..})  - runs the lambda; a crash / exception inside is logged with module+offset,
//                                   breadcrumbs and call stack instead of killing the game. Returns false on failure.
//                                   After 30 failures the guard is switched off (logged) so the game keeps running.
//   diag::Count("name", ok)       - result counter (ok / failed) for things like "building placed"
// Output: DistrictPlanner.log (FAULT / EXCEPTION / METRICS lines) and DistrictPlanner.metrics.txt (table, every 30 s).
#include <atomic>
#include <exception>

namespace diag {
    struct Stat {
        const char* name;
        std::atomic<long long> calls{ 0 }, fails{ 0 }, okCount{ 0 }, totalUs{ 0 }, maxUs{ 0 };
        std::atomic<unsigned> lastFailTick{ 0 };
        char lastFail[160] = "";
        std::atomic<bool> disabled{ false };
    };
    Stat* Get(const char* name);                       // registered once per name (pointer identity or text)
    void Install();                                    // crash handlers; call once from DllMain
    void Tick();                                       // writes the metrics file every 30 s (any thread)
    void DumpNow(const char* reason, bool logLine = true);
    void Count(const char* name, bool ok);
    void Fail(const char* name, const char* fmt, ...); // a logical failure (not a crash) with a reason

    struct Scope {
        Stat* s; long long t0;
        explicit Scope(Stat* st);
        ~Scope();
    };

    bool RunGuarded(Stat* s, void (*fn)(void*), void* ctx);
    void CppFailure(const char* what);                 // records a C++ exception for the innermost guard

    template <class F> bool Guard(Stat* s, F&& f) {
        if (s->disabled) return false;
        auto tramp = [](void* c) {
            try { (*(F*)c)(); }
            catch (const std::exception& e) { CppFailure(e.what()); }
            catch (...) { CppFailure("unknown C++ exception"); }
        };
        return RunGuarded(s, tramp, (void*)&f);
    }
    template <class F> bool Guard(const char* name, F&& f) { return Guard(Get(name), f); }
}

#define DIAG_CAT2(a, b) a##b
#define DIAG_CAT(a, b) DIAG_CAT2(a, b)
#define DIAG_SCOPE(n) static diag::Stat* DIAG_CAT(_dgs, __LINE__) = diag::Get(n); diag::Scope DIAG_CAT(_dgc, __LINE__)(DIAG_CAT(_dgs, __LINE__))
#define DIAG_GUARD(n, body) ([&]() -> bool { static diag::Stat* _s = diag::Get(n); return diag::Guard(_s, [&]() { body; }); }())

// Offline check (exit code 1 = a loop): a two-point rail route on flat ground that leaves a switch with a forced heading (the user's loop, 2026-12-15):
//   loop_test [rMin] [x1 z1 x2 z2 headingDeg]  - prints route length vs the straight distance, and the pieces.
#include "../src/route_core.h"
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
static float Flat(float, float) { return 20.0f; }
int main(int argc, char** argv) {
    const float rMin = argc > 1 ? (float)atof(argv[1]) : 106.0f;
    float ax = -3044, az = -3835, bx = -3124, bz = -3857, hd = -127;
    if (argc > 6) { ax = (float)atof(argv[2]); az = (float)atof(argv[3]); bx = (float)atof(argv[4]); bz = (float)atof(argv[5]); hd = (float)atof(argv[6]); }
    rc::Opt o; o.gMax = 0.035f; o.rMin = rMin; o.rMinFloor = std::min(rMin, 66.0f); o.side = 6; o.sep = 24 + 6 + 4; if (getenv("LT_NOEASE")) o.rMinFloor = 0; if (getenv("LT_SEP")) o.sep = (float)atof(getenv("LT_SEP")); if (getenv("LT_SIDE")) o.side = (float)atof(getenv("LT_SIDE")); o.cellK = 18; o.arcMaxLen = 90; o.arcMaxTurn = 1.57f; o.wDk = 10;
    std::vector<rc::Stop> S;
    if (getenv("LT_FREE")) { S.push_back({ -2750, -3550, NAN, NAN, 0 }); S.push_back({ -2990, -3790, NAN, NAN, 0 }); ax = -2750; az = -3550; bx = -2990; bz = -3790; }   // (a free start heading: the ring of 2026-12-15)
    else {
    S.push_back({ ax + 45, az + 35, NAN, NAN, 0 });
    S.push_back({ ax, az, hd * 3.14159265f / 180, NAN, 1 });
    S.push_back({ bx, bz, NAN, NAN, 0 }); }
    auto makeGrid = [&](rc::Grid& g, const std::vector<rc::Pose>& pts) {
        float lx = 1e9f, lz = 1e9f, hx = -1e9f, hz = -1e9f; for (auto& p : pts) { lx = std::min(lx, p.x); lz = std::min(lz, p.z); hx = std::max(hx, p.x); hz = std::max(hz, p.z); }
        const float margin = std::max(700.0f, 0.6f * hypotf(hx - lx, hz - lz));
        g.x0 = lx - margin; g.z0 = lz - margin; g.W = (int)((hx + margin - g.x0) / g.cell) + 1; g.H = (int)((hz + margin - g.z0) / g.cell) + 1;
        g.h.assign((size_t)g.W * g.H, 20.0f); g.f.assign(g.h.size(), 0); };
    rc::dbg = +[](const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); }; rc::Result r; if (!rc::Route(S, o, makeGrid, Flat, r)) { printf("NO WAY\n"); return 1; }
    float len = 0; for (auto& p : r.pieces) { len += hypotf(p.bx - p.ax, p.bz - p.az); }
    printf("expanded %d, pieces %zu, chord length %.0f m, straight A-B %.0f m, rUsed %.0f eased %d\n", r.expanded, r.pieces.size(), len, hypotf(bx - ax, bz - az), r.rUsed, r.eased);
    for (auto& p : r.pieces) printf("  %.0f %.0f -> %.0f %.0f %s\n", p.ax, p.az, p.bx, p.bz, p.curve ? "arc" : "line");
    const bool loop = len > 2.5f * hypotf(bx - ax, bz - az) + 57 + rMin;
    printf(loop ? "LOOP: the route winds %.1f times round the straight way\n" : "ok: %.1f times the straight way\n", len / hypotf(bx - ax, bz - az));
    return loop;
}

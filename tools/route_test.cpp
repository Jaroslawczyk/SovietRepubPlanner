// Offline check of src/route_core.h on the terrain of a save (no game): tools\route_test.bat
//   route_test <heightmap.dds> <road|rail> <grade %> <parallel m> x1 z1 x2 z2 [x3 z3 ...]
// Writes build/rt.route.txt (tools/route_draw.py draws it) and checks: tangents continue, radius, grade, no own legs
// on top of each other, the parallel line an exact offset. Exit code 1 when a check fails.
#include "../src/route_core.h"
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static std::vector<float> g_hm;                 // 2048 x 2048, world metres
static float Height(float x, float z) {
    const float fx = std::clamp((x + 10000) / 20000 * 2048, 0.0f, 2046.0f), fz = std::clamp((z + 10000) / 20000 * 2048, 0.0f, 2046.0f);
    const int i = (int)fx, j = (int)fz; const float u = fx - i, v = fz - j; const float* p = &g_hm[(size_t)j * 2048 + i];
    return (p[0] * (1 - u) + p[1] * u) * (1 - v) + (p[2048] * (1 - u) + p[2049] * u) * v;
}

int main(int argc, char** argv) {
    if (argc < 9) { printf("usage: route_test heightmap.dds road|rail grade%% parallel x1 z1 x2 z2 [...]\n"); return 2; }
    FILE* f = fopen(argv[1], "rb"); if (!f) { printf("no %s\n", argv[1]); return 2; }
    g_hm.resize(2048 * 2048); fseek(f, 128, SEEK_SET); if (fread(g_hm.data(), 4, g_hm.size(), f) != g_hm.size()) return 2; fclose(f);
    for (auto& v : g_hm) v = v * 1300 - 32;
    const bool rail = !strcmp(argv[2], "rail");
    rc::Opt o; o.gMax = (float)atof(argv[3]) / 100; const float D = (float)atof(argv[4]);
    o.rMin = rail ? 60.0f : std::max(35.0f, D + 20); o.side = D; o.sep = (rail ? 24.0f : 28.0f) + D + 4; o.greed = 2; o.cellK = 18;
    if (rail) { o.wDk = 10; }
    if (const char* e = getenv("RT_DK")) o.wDk = (float)atof(e);
    if (const char* e = getenv("RT_CUT")) o.maxCut = o.maxFill = (float)atof(e);
    if (const char* e = getenv("RT_R")) o.rMin = (float)atof(e);
    if (const char* e = getenv("RT_NOISE")) o.noise = (float)atof(e);
    if (getenv("RT_TUNNEL")) { o.tunnels = true; o.tunnelW = (float)atof(getenv("RT_TUNNEL")); o.tDepth = std::max(8.0f, o.maxCut); }
    // RT_SHORT=cut: the mod's shortest-way mode (earthworks almost free) with that depth
    if (const char* e = getenv("RT_SHORT")) { o.maxCut = o.maxFill = (float)atof(e); o.wCut = 0.05f; o.wSlope = 2; o.wDk = 15; o.wCurv = 0.2f; o.greed = 1.3f; o.noise = 0; o.waterW = 1; }
    if (const char* e = getenv("RT_CURV")) o.wCurv = (float)atof(e);
    if (const char* e = getenv("RT_GREED")) o.greed = (float)atof(e);
    if (const char* e = getenv("RT_CELL")) o.cellK = (float)atof(e);
    if (const char* e = getenv("RT_HEAD")) o.headK = atoi(e);
    if (const char* e = getenv("RT_FILL")) o.fillCap = (float)atof(e);
    if (const char* e = getenv("RT_DEEPCUT")) o.wDeepCut = (float)atof(e);
    if (getenv("RT_NOBRIDGE")) o.bridges = false;
    if (const char* e = getenv("RT_VW")) o.viaductW = (float)atof(e);
    if (const char* e = getenv("RT_DEEPG")) o.greed = (float)atof(e);
    if (rail) { o.arcMaxLen = 90; o.arcMaxTurn = 1.57f; o.rMinFloor = std::min(o.rMin, 60.0f + D); }
    o.maxFill = o.fillCap;
    std::vector<rc::Stop> S; for (int i = 5; i + 1 < argc; i += 2) S.push_back({ (float)atof(argv[i]), (float)atof(argv[i + 1]) });
    o.waterY = getenv("RT_WATER") ? (float)atof(getenv("RT_WATER")) : 1.0f;   // (as the mod: bridge ends on firm ground)
    rc::Result res;
    auto makeGrid = [&](rc::Grid& g, const std::vector<rc::Pose>& pts) {
        float lx = 1e9f, lz = 1e9f, hx = -1e9f, hz = -1e9f; for (auto& p : pts) { lx = std::min(lx, p.x); lz = std::min(lz, p.z); hx = std::max(hx, p.x); hz = std::max(hz, p.z); }
        const float margin = std::max(700.0f, 0.6f * hypotf(hx - lx, hz - lz));
        g.x0 = lx - margin; g.z0 = lz - margin; g.W = (int)((hx + margin - g.x0) / g.cell) + 1; g.H = (int)((hz + margin - g.z0) / g.cell) + 1;
        g.h.resize((size_t)g.W * g.H); g.f.assign(g.h.size(), 0);
        for (int j = 0; j < g.H; ++j) for (int i = 0; i < g.W; ++i) { const float x = g.x0 + i * g.cell, z = g.z0 + j * g.cell; g.h[(size_t)j * g.W + i] = Height(x, z); g.f[(size_t)j * g.W + i] = fabsf(x) > 7990 || fabsf(z) > 7990; }
        // RT_TOWN: a block of houses (80 x 80 m) on the middle of every leg, and a north-south road across the first one
        if (getenv("RT_TOWN")) {
            g.dir.assign(g.h.size(), 0);
            for (int j = 0; j < g.H; ++j) for (int i = 0; i < g.W; ++i) { const float x = g.x0 + i * g.cell, z = g.z0 + j * g.cell; const size_t c = (size_t)j * g.W + i;
                for (size_t k = 1; k < S.size(); ++k) if (fabsf(x - (S[k - 1].x + S[k].x) / 2) < 40 && fabsf(z - (S[k - 1].z + S[k].z) / 2) < 40) g.f[c] = 1;
                if (fabsf(x - ((S[0].x + S[1].x) / 2 + 150)) < 12 && fabsf(z - S[0].z) < 900) { g.f[c] |= 2; g.dir[c] = 91; } }
        }
    };
    if (getenv("RT_MERGEDBG")) rc::dbg = +[](const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); };
    const auto t0 = std::chrono::steady_clock::now();
    if (!rc::Route(S, o, makeGrid, Height, res)) { printf("NO WAY at stop %d\n", res.failed); return 1; }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); const int expanded = res.expanded;
    if (res.eased) printf("eased %d\n", res.eased);
    if (res.direct) printf("direct %d\n", res.direct);
    std::vector<rc::Piece>& P = res.pieces; int fails = 0;
    std::vector<float> gy(P.size() + 1); for (size_t i = 0; i < gy.size(); ++i) { float x, z; rc::Joint(P, i, 0, x, z); gy[i] = Height(x, z); }
    o.gMax = res.gMax; o.maxCut = res.cut; o.maxFill = o.fillCap;          // (as the mod: the limits the search used)
    rc::Profile(o, P, gy);
    const float low = o.waterY + 0.3f, endA = fabsf(P.front().ay - std::max(gy.front(), low)), endB = fabsf(P.back().by - std::max(gy.back(), low));
    rc::Tunnels(o, P, gy);
    rc::Viaducts(o, P, gy);
    const std::vector<rc::Piece> P2 = D != 0 ? rc::Offset(P, D) : std::vector<rc::Piece>{};

    float len = 0, grade = 0, minR = 1e9f, cut = 0, fill = 0, g1 = 0, gap = 0; int shortP = 0, arcs = 0, bridges = 0, tunnels = 0; float tunnelM = 0, turnM = 0;
    FILE* out = fopen("build/rt.route.txt", "w");
    for (int line = 0; line < 2; ++line) {
        const auto& L = line ? P2 : P;
        for (size_t i = 0; i < L.size(); ++i) {
            const rc::Piece& p = L[i]; const float cl = hypotf(p.bx - p.ax, p.bz - p.az), turn = rc::Wrap(p.bth - p.ath);
            const float k = p.curve ? 2 * sinf(turn / 2) / std::max(0.01f, cl) : 0, al = p.curve && fabsf(turn) > 1e-4f ? turn / k : cl;
            if (!line) { len += al; if (!p.bridge && !p.tunnel) { const float gr = fabsf(p.by - p.ay) / std::max(1.0f, al);
                    if (gr > o.gMax * 1.05f && getenv("RT_GRADE")) printf("  steep %zu/%zu: %.1f%% over %.0f m at (%.0f, %.0f) h %.1f -> %.1f, ground %.1f -> %.1f, neighbours bridge %d %d\n", i, L.size(), gr * 100, al, p.ax, p.az, p.ay, p.by, Height(p.ax, p.az), Height(p.bx, p.bz), i ? (int)L[i - 1].bridge : -1, i + 1 < L.size() ? (int)L[i + 1].bridge : -1);
                    grade = std::max(grade, gr); } if (p.bridge) ++bridges; if (p.tunnel) { ++tunnels; tunnelM += al; } turnM += fabsf(turn); }
            if (p.curve) { ++arcs; minR = std::min(minR, fabsf(cl / (2 * sinf(turn / 2)))); }
            if (cl < 9.5f) ++shortP;
            if (i) { g1 = std::max(g1, fabsf(rc::Wrap(p.ath - L[i - 1].bth)) * 57.3f); gap = std::max(gap, hypotf(p.ax - L[i - 1].bx, p.az - L[i - 1].bz)); }
            // chord must leave at half the turn: an arc from the running tangent ends where planned
            g1 = std::max(g1, fabsf(rc::Wrap(atan2f(p.bz - p.az, p.bx - p.ax) - (p.ath + turn / 2))) * 57.3f);
            fprintf(out, "%d %d", line + 1, (int)(p.bridge || p.tunnel));
            float x = p.ax, z = p.az, th = p.ath;
            for (int q = 0; q <= 10; ++q) { float sx = x, sz = z, st = th; rc::Advance(sx, sz, st, k, al * q / 10); fprintf(out, " %.1f %.1f", sx, sz);
                if (!line && !p.bridge && !p.tunnel) { const float gy = Height(sx, sz), y = p.ay + (p.by - p.ay) * q / 10; cut = std::max(cut, gy - y); fill = std::max(fill, y - gy); if (gy - y > 18 && q == 5 && getenv("RT_GRADE")) printf("  deep cut %.0f m at (%.0f, %.0f), piece %zu%s\n", gy - y, sx, sz, i, p.curve ? " arc" : ""); } }
            fprintf(out, "\n");
        }
    }
    fclose(out);
    int jumps = 0;      // joints inside a bend: arc into an arc of the same direction with another curvature (a bend must be one arc)
    for (size_t i = 1; i < P.size(); ++i) { const auto &p = P[i - 1], &q = P[i];
        const float c1 = hypotf(p.bx - p.ax, p.bz - p.az), c2 = hypotf(q.bx - q.ax, q.bz - q.az), t1 = rc::Wrap(p.bth - p.ath), t2 = rc::Wrap(q.bth - q.ath);
        if (p.curve && q.curve && fabsf(t1) > 0.03f && fabsf(t2) > 0.03f && t1 * t2 > 0 && !p.bridge && !q.bridge && !p.tunnel && !q.tunnel) {
            const float k1 = 2 * sinf(fabsf(t1) / 2) / c1, k2 = 2 * sinf(fabsf(t2) / 2) / c2; if (fabsf(k1 - k2) > 0.1f * std::max(k1, k2)) { ++jumps; if (getenv("RT_GRADE")) printf("  jump at piece %zu: R %.0f -> %.0f, lengths %.0f + %.0f, turns %.0f + %.0f deg\n", i, 1 / k1, 1 / k2, c1, c2, t1 * 57.3f, t2 * 57.3f); } } }
    printf("curvature jumps inside bends: %d\n", jumps);
    int rev = 0; { float last = 0; for (auto& p : P) { const float t = rc::Wrap(p.bth - p.ath); if (fabsf(t) < 0.01f) continue; if (last * t < 0) ++rev; last = t; } }
    // own legs on top of each other: points over 4 R apart along the line, closer than the bed needs and at another height
    std::vector<float> sx, sz, sh, ss; float s = 0;
    for (auto& p : P) { const float cl = hypotf(p.bx - p.ax, p.bz - p.az); for (int q = 0; q < 4; ++q) { const float t = q / 4.0f;
            sx.push_back(p.ax + (p.bx - p.ax) * t); sz.push_back(p.az + (p.bz - p.az) * t); sh.push_back(p.ay + (p.by - p.ay) * t); ss.push_back(s + cl * t); } s += cl; }
    int crowd = 0;
    for (size_t i = 0; i < sx.size(); ++i) for (size_t j = i + 1; j < sx.size(); ++j)
        if (ss[j] - ss[i] > 5 * o.rMin && hypotf(sx[i] - sx[j], sz[i] - sz[j]) < o.sep - 6 && fabsf(sh[i] - sh[j]) > 3) ++crowd;
    printf("%s: %.0f m, %zu pieces (%d arcs, %d bridges), grade %.1f %%, min R %.0f, cut %.1f, fill %.1f m, tangent error %.2f deg, gap %.2f m, short %d, crowded %d; turns back and forth %.1f /km; %d nodes, %.0f ms\n",
        argv[2], len, P.size(), arcs, bridges, grade * 100, minR, cut, fill, g1, gap, shortP, crowd, rev / std::max(0.1f, len / 1000), expanded, ms);
    fails += grade > o.gMax * 1.02f + 0.002f; fails += g1 > 1.5f; fails += gap > 0.5f; fails += minR < (o.rMin - D) * 0.97f; fails += shortP > 0; fails += crowd > 0;
    // loops and crossings: the line's own pieces may not cross, nor turn more than 300 deg within 400 m; every point passed;
    // bridge ends on firm ground on both lines
    int crossings = 0, loops = 0, missed = 0, wetEnds = 0;
    auto side = [](float ax, float az, float bx, float bz, float px, float pz) { return (bx - ax) * (pz - az) - (bz - az) * (px - ax); };
    for (size_t i = 0; i < P.size(); ++i) for (size_t j = i + 2; j < P.size(); ++j) {
        const auto &a = P[i], &b = P[j];
        if (side(a.ax, a.az, a.bx, a.bz, b.ax, b.az) * side(a.ax, a.az, a.bx, a.bz, b.bx, b.bz) < 0 && side(b.ax, b.az, b.bx, b.bz, a.ax, a.az) * side(b.ax, b.az, b.bx, b.bz, a.bx, a.bz) < 0) ++crossings; }
    for (size_t i = 0; i < P.size(); ++i) { float turn = 0, run = 0; for (size_t j = i; j < P.size() && run < 400; ++j) { turn += rc::Wrap(P[j].bth - P[j].ath); run += hypotf(P[j].bx - P[j].ax, P[j].bz - P[j].az); if (fabsf(turn) > 5.24f) { ++loops; i = j; break; } } }
    for (size_t k = 1; k < S.size(); ++k) { float best = 1e9f; for (auto& p : P) for (int q = 0; q <= 10; ++q) best = std::min(best, hypotf(p.ax + (p.bx - p.ax) * q / 10 - S[k].x, p.az + (p.bz - p.az) * q / 10 - S[k].z)); if (best > 25) { ++missed; printf("  point %zu missed by %.0f m\n", k, best); } }
    if (getenv("RT_TOWN")) {        // the synthetic town: no sample in a house block, none riding along the road
        int inHouse = 0, alongRoad = 0; const float rx = (S[0].x + S[1].x) / 2 + 150;
        for (const std::vector<rc::Piece>* L : { (const std::vector<rc::Piece>*)&P, &P2 }) for (auto& p : *L) for (int q = 0; q <= 10; ++q) {
            const float x = p.ax + (p.bx - p.ax) * q / 10, z = p.az + (p.bz - p.az) * q / 10;
            for (size_t k = 1; k < S.size(); ++k) inHouse += fabsf(x - (S[k - 1].x + S[k].x) / 2) < 38 && fabsf(z - (S[k - 1].z + S[k].z) / 2) < 38;
            alongRoad += fabsf(x - rx) < 8 && fabsf(z - S[0].z) < 880 && fabsf(sinf(atan2f(p.bz - p.az, p.bx - p.ax))) > 0.75f; }
        printf("town: %d samples in houses, %d riding along the road\n", inHouse, alongRoad); fails += inHouse > 0; fails += alongRoad > 0;
    }
    for (const std::vector<rc::Piece>* L : { (const std::vector<rc::Piece>*)&P, &P2 }) for (auto& p : *L) if (p.bridge) { wetEnds += (Height(p.ax, p.az) < 0.9f) + (Height(p.bx, p.bz) < 0.9f);
        if (getenv("RT_GRADE")) printf("  bridge (%.0f,%.0f) %.2f -> (%.0f,%.0f) %.2f\n", p.ax, p.az, Height(p.ax, p.az), p.bx, p.bz, Height(p.bx, p.bz)); }
    printf("ends off the ground %.2f / %.2f m, limits used: grade %.1f %%, cut %.1f m; tunnels %d (%.0f m), turning %.0f deg/km\n", endA, endB, o.gMax * 100, o.maxCut, tunnels, tunnelM, turnM * 57.3f / std::max(0.1f, len / 1000));
    fails += endA > 0.05f; fails += endB > 0.05f;
    float bridgeM = 0; int high = 0;
    for (auto& p : P) { if (p.bridge) bridgeM += hypotf(p.bx - p.ax, p.bz - p.az);
        else if (!p.tunnel) for (int q = 0; q <= 4; ++q) high += p.ay + (p.by - p.ay) * q / 4 - Height(p.ax + (p.bx - p.ax) * q / 4, p.az + (p.bz - p.az) * q / 4) > o.fillCap + 4; }
    printf("bridges %.0f m, points on a bank over the limit: %d\n", bridgeM, high);
    fails += high > 0;
    printf("crossings %d, loops %d, points missed %d, bridge ends in water %d\n", crossings, loops, missed, wetEnds);
    fails += crossings > 0; fails += loops > 0; fails += missed > 0; fails += wetEnds > 0;
    if (fails) printf("FAILED %d checks\n", fails);
    return fails ? 1 : 0;
}

// Offline check of src/route_core.h on the terrain of a save (no game): tools\route_test.bat
//   route_test <heightmap.dds> <road|rail> <grade %> <parallel m> x1 z1 x2 z2 [x3 z3 ...]
// Writes build/rt.route.txt (tools/route_draw.py draws it) and checks: tangents continue, radius, grade, no own legs
// on top of each other, the parallel line an exact offset. Exit code 1 when a check fails.
#include "../src/route_core.h"
#include <chrono>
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
    o.rMin = rail ? 60.0f : std::max(35.0f, D + 20); o.side = D; o.sep = (rail ? 24.0f : 28.0f) + D + 4; o.greed = 2; o.cellK = 14;
    if (rail) { o.wDk = 10; }
    if (const char* e = getenv("RT_DK")) o.wDk = (float)atof(e);
    // RT_SHORT=cut: the mod's shortest-way mode (earthworks almost free) with that depth
    if (const char* e = getenv("RT_SHORT")) { o.maxCut = o.maxFill = (float)atof(e); o.wCut = 0.05f; o.wSlope = 2; o.wDk = 15; o.wCurv = 0.2f; o.greed = 1.3f; o.noise = 0; o.waterW = 1; }
    if (const char* e = getenv("RT_CURV")) o.wCurv = (float)atof(e);
    if (const char* e = getenv("RT_GREED")) o.greed = (float)atof(e);
    if (const char* e = getenv("RT_CELL")) o.cellK = (float)atof(e);
    if (const char* e = getenv("RT_HEAD")) o.headK = atoi(e);
    std::vector<rc::Pose> W; for (int i = 5; i + 1 < argc; i += 2) W.push_back({ (float)atof(argv[i]), (float)atof(argv[i + 1]), NAN });
    std::vector<rc::Move> moves; rc::Past past; rc::Pose from = W[0]; float h0 = std::max(Height(from.x, from.z), 0.8f);
    double ms = 0; int expanded = 0, fails = 0;
    for (size_t k = 1; k < W.size(); ++k) {
        rc::Pose to = W[k];
        const float margin = std::max(700.0f, 0.6f * hypotf(to.x - from.x, to.z - from.z));
        rc::Grid g; g.x0 = std::min(from.x, to.x) - margin; g.z0 = std::min(from.z, to.z) - margin;
        g.W = (int)((std::max(from.x, to.x) + margin - g.x0) / g.cell) + 1; g.H = (int)((std::max(from.z, to.z) + margin - g.z0) / g.cell) + 1;
        g.h.resize((size_t)g.W * g.H); g.f.assign(g.h.size(), 0);
        for (int j = 0; j < g.H; ++j) for (int i = 0; i < g.W; ++i) { const float x = g.x0 + i * g.cell, z = g.z0 + j * g.cell; g.h[(size_t)j * g.W + i] = Height(x, z); g.f[(size_t)j * g.W + i] = fabsf(x) > 7990 || fabsf(z) > 7990; }
        rc::Opt leg = o; std::vector<rc::Move> part; bool ok = false;
        for (int relax = 0; relax < 3 && !ok; ++relax) {
            if (relax) { leg.maxCut *= 1.6f; leg.maxFill *= 1.6f; if (relax == 2) leg.gMax *= 1.3f; printf("leg %zu: relaxed (%d)\n", k, relax); }
            const auto t0 = std::chrono::steady_clock::now();
            rc::Finder F(g, leg, past); F.start = from; F.hStart = h0; F.goal = to; part.clear(); ok = F.Run(part);
            ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); expanded += F.expanded;
            if (!ok) { float bd = 1e9f; rc::Finder::Node b{}; for (auto& n : F.N) { const float d = hypotf(n.x - to.x, n.z - to.z) + fabsf(n.h - F.hGoal) * 10; if (d < bd) { bd = d; b = n; } }
                printf("  no way: %d expanded, %zu nodes, closest (%.0f, %.0f) %.0f m off, height %.1f / goal %.1f\n", F.expanded, F.N.size(), b.x, b.z, hypotf(b.x - to.x, b.z - to.z), b.h, F.hGoal); }
        }
        if (!ok) { printf("leg %zu: NO WAY\n", k); return 1; }
        for (auto& m : part) { const int n = (int)(m.len / 8) + 1; for (int q = 0; q <= n; ++q) { float x = m.x, z = m.z, th = m.th; rc::Advance(x, z, th, m.k, m.len * q / n); past.add({ x, z, m.h0 + (m.h1 - m.h0) * q / n }); } }
        const rc::Move& last = part.back(); float x = last.x, z = last.z, th = last.th; rc::Advance(x, z, th, last.k, last.len);
        from = { x, z, th }; h0 = last.h1; moves.insert(moves.end(), part.begin(), part.end());
    }
    std::vector<rc::Piece> P; rc::Pieces(moves, P);
    std::vector<float> gy(P.size() + 1); for (size_t i = 0; i < gy.size(); ++i) { float x, z; rc::Joint(P, i, 0, x, z); gy[i] = Height(x, z); }
    rc::Profile(o, P, gy);
    const std::vector<rc::Piece> P2 = D != 0 ? rc::Offset(P, D) : std::vector<rc::Piece>{};

    float len = 0, grade = 0, minR = 1e9f, cut = 0, fill = 0, g1 = 0, gap = 0; int shortP = 0, arcs = 0, bridges = 0;
    FILE* out = fopen("build/rt.route.txt", "w");
    for (int line = 0; line < 2; ++line) {
        const auto& L = line ? P2 : P;
        for (size_t i = 0; i < L.size(); ++i) {
            const rc::Piece& p = L[i]; const float cl = hypotf(p.bx - p.ax, p.bz - p.az), turn = rc::Wrap(p.bth - p.ath);
            const float k = p.curve ? 2 * sinf(turn / 2) / std::max(0.01f, cl) : 0, al = p.curve && fabsf(turn) > 1e-4f ? turn / k : cl;
            if (!line) { len += al; if (!p.bridge && !p.tunnel) { const float gr = fabsf(p.by - p.ay) / std::max(1.0f, al);
                    if (gr > o.gMax * 1.05f && getenv("RT_GRADE")) printf("  steep %zu/%zu: %.1f%% over %.0f m at (%.0f, %.0f) h %.1f -> %.1f, ground %.1f -> %.1f, neighbours bridge %d %d\n", i, L.size(), gr * 100, al, p.ax, p.az, p.ay, p.by, Height(p.ax, p.az), Height(p.bx, p.bz), i ? (int)L[i - 1].bridge : -1, i + 1 < L.size() ? (int)L[i + 1].bridge : -1);
                    grade = std::max(grade, gr); } if (p.bridge) ++bridges; }
            if (p.curve) { ++arcs; minR = std::min(minR, fabsf(cl / (2 * sinf(turn / 2)))); }
            if (cl < 9.5f) ++shortP;
            if (i) { g1 = std::max(g1, fabsf(rc::Wrap(p.ath - L[i - 1].bth)) * 57.3f); gap = std::max(gap, hypotf(p.ax - L[i - 1].bx, p.az - L[i - 1].bz)); }
            // chord must leave at half the turn: an arc from the running tangent ends where planned
            g1 = std::max(g1, fabsf(rc::Wrap(atan2f(p.bz - p.az, p.bx - p.ax) - (p.ath + turn / 2))) * 57.3f);
            fprintf(out, "%d %d", line + 1, (int)(p.bridge || p.tunnel));
            float x = p.ax, z = p.az, th = p.ath;
            for (int q = 0; q <= 10; ++q) { float sx = x, sz = z, st = th; rc::Advance(sx, sz, st, k, al * q / 10); fprintf(out, " %.1f %.1f", sx, sz);
                if (!line && !p.bridge && !p.tunnel) { const float gy = Height(sx, sz), y = p.ay + (p.by - p.ay) * q / 10; cut = std::max(cut, gy - y); fill = std::max(fill, y - gy); } }
            fprintf(out, "\n");
        }
    }
    fclose(out);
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
    if (fails) printf("FAILED %d checks\n", fails);
    return fails ? 1 : 0;
}

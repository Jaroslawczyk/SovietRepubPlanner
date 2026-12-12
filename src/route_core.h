#pragma once
// Route geometry (user 2026-12-12: "beautiful serpentines up the mountains, soft turns, no squiggles"): a Hybrid A* over
// straights and arcs that carries the road's own height, so the path is born with turns of the radius asked, a grade
// within the limit and switchbacks up slopes. No game calls: the mod and tools/route_test.cpp feed it a grid.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <queue>
#include <unordered_map>
#include <vector>

namespace rc {
constexpr float kPi = 3.14159265f;

struct Grid {                                   // the map round one leg
    float x0 = 0, z0 = 0, cell = 8; int W = 0, H = 0;
    std::vector<float> h;                       // terrain height, W x H
    std::vector<unsigned char> f;               // 1: blocked (building, road bend for rail), 2: a road here
    int idx(float x, float z) const { int i = (int)lroundf((x - x0) / cell), j = (int)lroundf((z - z0) / cell); return i < 0 || j < 0 || i >= W || j >= H ? -1 : j * W + i; }
    float at(float x, float z) const {          // bilinear
        const float fx = std::clamp((x - x0) / cell, 0.0f, W - 1.001f), fz = std::clamp((z - z0) / cell, 0.0f, H - 1.001f);
        const int i = (int)fx, j = (int)fz; const float u = fx - i, v = fz - j; const float* p = &h[(size_t)j * W + i];
        return (p[0] * (1 - u) + p[1] * u) * (1 - v) + (p[W] * (1 - u) + p[W + 1] * u) * v;
    }
};

struct Pose { float x, z, th; };                // th: NAN = any heading

struct Opt {
    float rMin = 35, gMax = 0.08f, maxCut = 8, maxFill = 8, waterY = 0.5f;
    float side = 0;                             // the parallel line, m to the left (0: none): it must be free and dry too
    float sep = 40;                             // axis distance to the route's own earlier legs
    bool bridges = true, tunnels = false;
    float portal = -4;                           // tunnel ends: metres under the ground
    float wCut = 1.0f, wSlope = 20, wCurv = 0.4f, wDk = 40, roadW = 1.5f, waterW = 6, tunnelW = 3, noise = 0.08f, greed = 2.0f;
    unsigned seed = 1;
    int maxNodes = 1500000;
    float cellK = 14; int headK = 24;          // search states closer than this (and in height) are one
};

struct Move { float x, z, th, k, len, h0, h1; char type; };   // from (x, z, th), curvature, length; type 0 road, 1 wet (bridge), 2 tunnel
struct Sample { float x, z, h; };               // points of the legs already routed

inline void Advance(float& x, float& z, float& th, float k, float len) {
    if (fabsf(k) < 1e-6f) { x += cosf(th) * len; z += sinf(th) * len; return; }
    const float t1 = th + k * len;
    x += (sinf(t1) - sinf(th)) / k; z += (cosf(th) - cosf(t1)) / k; th = t1;
}
inline float Wrap(float a) { return remainderf(a, 2 * kPi); }

struct Past {                                   // spatial hash of earlier legs
    std::unordered_map<uint64_t, std::vector<Sample>> m;
    static uint64_t key(int i, int j) { return ((uint64_t)(uint32_t)i << 32) | (uint32_t)j; }
    void add(const Sample& s) { m[key((int)floorf(s.x / 32), (int)floorf(s.z / 32))].push_back(s); }
    bool near(float x, float z, float h, float sep, float sx, float sz) const {   // (sx, sz: where this leg starts - exempt)
        if (m.empty() || hypotf(x - sx, z - sz) < sep * 2) return false;
        const int i = (int)floorf(x / 32), j = (int)floorf(z / 32), r = (int)(sep / 32) + 1;
        for (int a = i - r; a <= i + r; ++a) for (int b = j - r; b <= j + r; ++b) {
            auto f = m.find(key(a, b)); if (f == m.end()) continue;
            for (auto& s : f->second) if (hypotf(x - s.x, z - s.z) < sep && fabsf(h - s.h) > 1.5f) return true;
        }
        return false;
    }
};

// ---------------------------------------------------------------------------------------------------------------- search
struct Finder {
    const Grid& g; const Opt& o; const Past& past;
    struct Node { float x, z, th, h, g, s, k; int parent; char type; };
    std::vector<Node> N;
    Pose start, goal; float hStart = 0, hGoal = NAN; float ds = 24;
    std::vector<float> D; int DW = 0, DH = 0; float Dc = 32;   // distance to the goal round obstacles, climbing included
    std::vector<float> nz; int NW = 0;                          // seeded noise
    int expanded = 0;
    Finder(const Grid& g_, const Opt& o_, const Past& p_) : g(g_), o(o_), past(p_) {}

    float Noise(float x, float z) const {
        const float fx = std::max(0.0f, (x - g.x0) / 80), fz = std::max(0.0f, (z - g.z0) / 80); const int i = (int)fx, j = (int)fz; const float u = fx - i, v = fz - j;
        const float* p = &nz[(size_t)j * NW + i];
        return ((p[0] * (1 - u) + p[1] * u) * (1 - v) + (p[NW] * (1 - u) + p[NW + 1] * u) * v - 0.5f) * 2 * o.noise;
    }
    // one primitive from (x, z, th) at height h; h1, cost, wet out. toGoal >= 0: metres left after it to the goal, whose
    // height must still be reachable.
    bool Walk(float x, float z, float th, float k, float len, float h, int parent, float sAt, float toGoal, float hTo,
              float& h1, float& cost, bool& wet) {
        const int n = std::max(2, (int)ceilf(len / 8)); const float dl = len / n;
        cost = 0; wet = false; float hh = h;
        const bool afterWet = parent >= 0 && N[parent].type == 1;
        for (int i = 1; i <= n; ++i) {
            float px = x, pz = z, pt = th; Advance(px, pz, pt, k, dl * i);
            const float lx = px - sinf(pt) * o.side, lz = pz + cosf(pt) * o.side;
            const int c = g.idx(px, pz), c2 = o.side != 0 ? g.idx(lx, lz) : c;
            if (c < 0 || c2 < 0 || (g.f[c] & 1) || (g.f[c2] & 1)) return false;
            const float gy = g.at(px, pz), gy2 = o.side != 0 ? g.at(lx, lz) : gy;
            const bool w = gy < o.waterY || gy2 < o.waterY;
            if (w) { if (!o.bridges) return false; wet = true; }
            const float remain = toGoal < 0 ? -1.0f : toGoal + len - dl * i;
            float nh = w ? std::max(hh, o.waterY + 0.5f) : std::clamp(gy, hh - o.gMax * dl, hh + o.gMax * dl);
            if (remain >= 0) nh = std::clamp(nh, hTo - o.gMax * remain, hTo + o.gMax * remain);
            if (fabsf(nh - hh) > o.gMax * dl * 1.3f + 0.05f) return false;
            const float cut = gy - nh, fill = nh - gy;
            // (at the very ends the road meets the ground as it is)
            const bool nearEnd = hypotf(px - start.x, pz - start.z) < 40 || hypotf(px - goal.x, pz - goal.z) < 40;
            if (!w && !nearEnd && (cut > o.maxCut || fill > o.maxFill)) return false;
            // the bench across the slope: ground 8 m aside against the road's height (a shelf cut into a steep side)
            float cross = 0;
            if (!w) for (float a : { -8.0f, 8.0f }) cross += fabsf(g.at(px - sinf(pt) * a, pz + cosf(pt) * a) - nh);
            const float d = w ? 0 : (fabsf(cut) + 0.25f * cross) / 5, gr = fabsf(nh - hh) / dl;
            cost += dl * (1 + o.wCut * d * d * 0.5f + o.wSlope * gr * gr + ((g.f[c] & 2) ? o.roadW : 0) + (w ? o.waterW : 0) + Noise(px, pz));
            hh = nh;
        }
        // a bridge is straight, and so is the way onto and off it
        if (wet && (k != 0 || (parent >= 0 && N[parent].k != 0))) return false;
        if (afterWet && !wet && k != 0) return false;
        // own earlier way: the legs before this one, and this leg beyond the last 2.5 R
        float ex = x, ez = z, et = th; Advance(ex, ez, et, k, len);
        if (past.near(ex, ez, hh, o.sep, start.x, start.z)) return false;
        const float back = std::max(3.2f * o.rMin, o.sep * 2);
        for (int j = parent; j >= 0;) {
            const Node& m = N[j]; const float d = hypotf(ex - m.x, ez - m.z);
            if (sAt + len - m.s > back) {
                const float need = o.sep + std::min(30.0f, 1.5f * fabsf(hh - m.h));
                if (d < need) return false;
            }
            int skip = std::max(1, (int)((d - o.sep - 30) / ds));    // (the way cannot close in faster than ds a node)
            while (skip-- && j >= 0) j = N[j].parent;
        }
        h1 = hh; return true;
    }

    void BuildHeuristic() {
        DW = (int)((g.W - 1) * g.cell / Dc) + 1; DH = (int)((g.H - 1) * g.cell / Dc) + 1;
        D.assign((size_t)DW * DH, 1e30f);
        std::vector<float> hy((size_t)DW * DH); std::vector<char> blk((size_t)DW * DH, 0);
        for (int j = 0; j < DH; ++j) for (int i = 0; i < DW; ++i) {
            const float x = g.x0 + i * Dc, z = g.z0 + j * Dc; const int c = g.idx(x, z);
            hy[(size_t)j * DW + i] = g.at(x, z);
            blk[(size_t)j * DW + i] = c < 0 || (g.f[c] & 1) || (!o.bridges && g.at(x, z) < o.waterY);
        }
        typedef std::pair<float, int> QE; std::priority_queue<QE, std::vector<QE>, std::greater<QE>> q;
        const int gi = std::clamp((int)lroundf((goal.x - g.x0) / Dc), 0, DW - 1), gj = std::clamp((int)lroundf((goal.z - g.z0) / Dc), 0, DH - 1);
        D[(size_t)gj * DW + gi] = 0; q.push({ 0.0f, gj * DW + gi });
        static const int di[8] = { 1, 1, 0, -1, -1, -1, 0, 1 }, dj[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
        while (!q.empty()) {
            auto [d, c] = q.top(); q.pop(); if (d > D[c]) continue;
            const int ci = c % DW, cj = c / DW;
            for (int k = 0; k < 8; ++k) {
                const int ni = ci + di[k], nj = cj + dj[k]; if (ni < 0 || nj < 0 || ni >= DW || nj >= DH) continue;
                const int n = nj * DW + ni; if (blk[n]) continue;
                const float L = hypotf((float)di[k], (float)dj[k]) * Dc, dh = fabsf(hy[n] - hy[c]);
                // too steep a step costs the extra way a road needs to gain that height
                const float cost = L + std::max(0.0f, dh - o.gMax * L) / o.gMax * 0.6f + (hy[n] < o.waterY ? L * o.waterW : 0);
                if (d + cost < D[n]) { D[n] = d + cost; q.push({ d + cost, n }); }
            }
        }
    }
    float H(float x, float z, float h) const {
        const int i = std::clamp((int)lroundf((x - g.x0) / Dc), 0, DW - 1), j = std::clamp((int)lroundf((z - g.z0) / Dc), 0, DH - 1);
        float d = D[(size_t)j * DW + i]; if (d > 1e29f) d = hypotf(x - goal.x, z - goal.z);
        d = std::max(d - Dc, hypotf(x - goal.x, z - goal.z));
        return std::max(d, fabsf(h - hGoal) / o.gMax) * o.greed;
    }

    // the last stretch to the goal worked out exactly: arc + straight (+ arc when the goal has a heading)
    struct Seg { float k, len; };
    void Candidates(const Node& a, const Pose& to, float R, std::vector<std::vector<Seg>>& out) const {
        auto mod = [](float v) { v = fmodf(v, 2 * kPi); return v < 0 ? v + 2 * kPi : v; };
        if (std::isnan(to.th)) {
            const float dx = to.x - a.x, dz = to.z - a.z, d = hypotf(dx, dz);
            if (d > 10 && fabsf(Wrap(atan2f(dz, dx) - a.th)) < 0.02f) out.push_back({ { 0, d } });
            for (int s : { 1, -1 }) {
                const float cx = a.x - sinf(a.th) * R * s, cz = a.z + cosf(a.th) * R * s, ex = to.x - cx, ez = to.z - cz, e = hypotf(ex, ez);
                if (e < R) continue;
                const float tang = sqrtf(e * e - R * R), th1 = atan2f(ez, ex) + s * asinf(R / e);   // heading of the straight
                const float turn = mod(s * (th1 - a.th));
                out.push_back({ { s / R, turn * R }, { 0, tang } });
            }
            return;
        }
        for (int s0 : { 1, -1 }) for (int s1 : { 1, -1 }) {             // Dubins: arc - straight - arc
            const float c0x = a.x - sinf(a.th) * R * s0, c0z = a.z + cosf(a.th) * R * s0;
            const float c1x = to.x - sinf(to.th) * R * s1, c1z = to.z + cosf(to.th) * R * s1;
            const float dx = c1x - c0x, dz = c1z - c0z, d = hypotf(dx, dz); float th, len;
            if (s0 == s1) { th = atan2f(dz, dx); len = d; }
            else { if (d < 2 * R) continue; len = sqrtf(d * d - 4 * R * R); th = atan2f(dz, dx) + s0 * atan2f(2 * R, len); }
            const float t0 = mod(s0 * (th - a.th)), t1 = mod(s1 * (to.th - th));
            out.push_back({ { s0 / R, t0 * R }, { 0, len }, { s1 / R, t1 * R } });
        }
    }
    // the found way evened out: stretches replaced by one arc - straight - arc between the same poses where that is no
    // dearer (the search's 24 m steps leave small turns back and forth)
    void Smooth(std::vector<Move>& M) {
        auto turnCost = [&](float prev, const std::vector<Move>& q, float next, bool hasNext) {
            float c = 0, k = prev; for (auto& m : q) { c += o.wDk * o.rMin * fabsf(m.k - k) + (m.k != 0 ? o.wCurv * fabsf(m.k) * o.rMin * m.len : 0); k = m.k; }
            return c + (hasNext ? o.wDk * o.rMin * fabsf(next - k) : 0); };
        for (int window : { 24, 14, 8, 4 }) for (size_t i = 0; i + 1 < M.size(); ++i) {
            const size_t j = std::min(M.size(), i + window); if (j - i < 2) continue;
            bool road = true; for (size_t q = i; q < j; ++q) road = road && M[q].type == 0; if (!road) continue;
            N.clear(); N.push_back({ M[0].x, M[0].z, M[0].th, M[0].h0, 0, 0, 0, -1, 0 });
            for (size_t q = 0; q < i; ++q) { float x = M[q].x, z = M[q].z, th = M[q].th; Advance(x, z, th, M[q].k, M[q].len);
                N.push_back({ x, z, th, M[q].h1, 0, N.back().s + M[q].len, M[q].k, (int)q, (char)M[q].type }); }
            const Node a = N.back(); const int root = (int)N.size() - 1;
            Pose to{ M[j - 1].x, M[j - 1].z, M[j - 1].th }; { float th = to.th; Advance(to.x, to.z, th, M[j - 1].k, M[j - 1].len); to.th = th; }
            const float hTo = M[j - 1].h1, prevK = i ? M[i - 1].k : 0, nextK = j < M.size() ? M[j].k : 0;
            float old = 0; {   float h = a.h, s0 = a.s; int parent = root; bool ok = true;
                for (size_t q = i; q < j; ++q) { float h1, c; bool wet; if (!Walk(M[q].x, M[q].z, M[q].th, M[q].k, M[q].len, h, parent, s0, -1, 0, h1, c, wet)) { ok = false; break; }
                    old += c; h = h1; s0 += M[q].len; }
                if (!ok) old = 1e30f; else old += turnCost(prevK, std::vector<Move>(M.begin() + i, M.begin() + j), nextK, j < M.size()); }
            std::vector<Move> best; float bestC = old;
            for (float R : { 2.5f * o.rMin, o.rMin }) {
                std::vector<std::vector<Seg>> C; Candidates(a, to, R, C);
                for (auto& c : C) {
                    float total = 0; bool ok = true; std::vector<Seg> segs;
                    for (auto& sg : c) { if (sg.len < 0.5f || (sg.k != 0 && fabsf(sg.k * sg.len) < 0.035f)) continue;
                        if (sg.len < (sg.k != 0 ? 18.0f : 10.0f) || (sg.k != 0 && fabsf(sg.k * sg.len) > kPi * 1.45f)) { ok = false; break; } segs.push_back(sg); total += sg.len; }
                    float oldLen = 0; for (size_t q = i; q < j; ++q) oldLen += M[q].len;
                    if (!ok || segs.empty() || total > oldLen * 1.02f + 1) continue;
                    N.resize(root + 1); std::vector<Move> mv; int parent = root; float x = a.x, z = a.z, th = a.th, h = a.h, s0 = a.s, left = total, cost = 0;
                    for (auto& sg : segs) { const int n = std::max(1, (int)ceilf(sg.len / ds));
                        for (int q = 0; q < n && ok; ++q) { const float L = sg.len / n; left -= L; float h1, cc; bool wet;
                            ok = Walk(x, z, th, sg.k, L, h, parent, s0, left, hTo, h1, cc, wet) && !wet; if (!ok) break;
                            mv.push_back({ x, z, th, sg.k, L, h, h1, 0 }); Advance(x, z, th, sg.k, L); h = h1; s0 += L; cost += cc;
                            N.push_back({ x, z, th, h, 0, s0, sg.k, parent, 0 }); parent = (int)N.size() - 1; }
                        if (!ok) break; }
                    if (!ok || hypotf(x - to.x, z - to.z) > 0.15f || fabsf(Wrap(th - to.th)) > 0.004f || fabsf(h - hTo) > 1.0f) continue;
                    cost += turnCost(prevK, mv, nextK, j < M.size());
                    if (cost < bestC) { bestC = cost; best = mv; }
                }
            }
            if (!best.empty()) { M.erase(M.begin() + i, M.begin() + j); M.insert(M.begin() + i, best.begin(), best.end()); }
        }
    }
    bool Finish(int ni, std::vector<Move>& out) {
        const Node a = N[ni];
        std::vector<std::vector<Seg>> C; Candidates(a, goal, o.rMin, C);
        std::sort(C.begin(), C.end(), [](const std::vector<Seg>& p, const std::vector<Seg>& q) {
            float a = 0, b = 0; for (auto& s : p) a += s.len; for (auto& s : q) b += s.len; return a < b; });
        for (auto& c : C) {
            float total = 0; bool ok = true;
            std::vector<Seg> segs;
            for (auto& s : c) {
                if (s.len < 0.5f) continue;
                // a turn under 2 degrees is no turn; pieces under 10 m are refused by the game
                if (s.k != 0 && fabsf(s.k * s.len) < 0.035f) continue;
                if (s.len < (s.k != 0 ? 18.0f : 10.0f)) { ok = false; break; }
                if (s.k != 0 && fabsf(s.k * s.len) > kPi * 1.45f) { ok = false; break; }   // (no loops)
                segs.push_back(s); total += s.len;
            }
            if (!ok || segs.empty() || total > 14 * o.rMin || fabsf(hGoal - a.h) > o.gMax * total + 0.5f) continue;
            const size_t keep = N.size(); int parent = ni; float x = a.x, z = a.z, th = a.th, h = a.h, s = a.s, left = total;
            for (auto& sg : segs) {
                const int n = std::max(1, (int)ceilf(sg.len / ds));
                for (int q = 0; q < n && ok; ++q) {
                    const float L = sg.len / n; left -= L; float h1, cost; bool wet;
                    ok = Walk(x, z, th, sg.k, L, h, parent, s, left, hGoal, h1, cost, wet);
                    if (!ok) break;
                    Advance(x, z, th, sg.k, L); h = h1; s += L;
                    N.push_back({ x, z, th, h, 0, s, sg.k, parent, (char)(wet ? 1 : 0) }); parent = (int)N.size() - 1;
                }
                if (!ok) break;
            }
            if (ok && hypotf(x - goal.x, z - goal.z) < 2 && fabsf(h - hGoal) < 1.0f) { Trace(parent, out); Smooth(out); return true; }
            N.resize(keep);
        }
        return false;
    }
    void Trace(int i, std::vector<Move>& out) const {
        std::vector<int> chain; for (int j = i; j >= 0; j = N[j].parent) chain.push_back(j);
        std::reverse(chain.begin(), chain.end());
        for (size_t q = 1; q < chain.size(); ++q) {
            const Node &a = N[chain[q - 1]], &b = N[chain[q]];
            if (b.type == 2) { out.push_back({ a.x, a.z, a.th, 0, hypotf(b.x - a.x, b.z - a.z), a.h, b.h, 2 }); continue; }
            out.push_back({ a.x, a.z, a.th, b.k, b.s - a.s, a.h, b.h, b.type });
        }
    }

    bool Run(std::vector<Move>& out) {
        ds = std::clamp(o.rMin * 0.6f, 20.0f, 32.0f);
        NW = (int)((g.W - 1) * g.cell / 80) + 3; nz.resize((size_t)NW * ((int)((g.H - 1) * g.cell / 80) + 3));
        unsigned rs = o.seed * 2654435761u + 17; for (auto& v : nz) { rs = rs * 1664525u + 1013904223u; v = (rs >> 8) / 16777216.0f; }
        if (std::isnan(hGoal)) hGoal = std::max(g.at(goal.x, goal.z), o.waterY + 0.5f);
        BuildHeuristic();
        const float ks[5] = { 0, 1 / o.rMin, -1 / o.rMin, 0.4f / o.rMin, -0.4f / o.rMin };
        const float cellK = o.cellK; const int headK = o.headK;
        typedef std::pair<float, int> QE; std::priority_queue<QE, std::vector<QE>, std::greater<QE>> q;
        std::unordered_map<uint64_t, float> best; best.reserve(1 << 20);
        N.reserve(1 << 20);
        auto key = [&](float x, float z, float th, float h) {
            const int ix = (int)((x - g.x0) / cellK), iz = (int)((z - g.z0) / cellK);
            int it = (int)((Wrap(th) + kPi) / (2 * kPi) * headK) % headK;
            const int hb = std::clamp((int)lroundf((h - g.at(x, z)) / 6) + 2, 0, 4);
            return ((uint64_t)ix << 40) | ((uint64_t)iz << 16) | ((uint64_t)it << 8) | (uint64_t)hb;
        };
        for (int i = 0; i < (std::isnan(start.th) ? 24 : 1); ++i) {
            const float th = std::isnan(start.th) ? i * 2 * kPi / 24 : start.th;
            N.push_back({ start.x, start.z, th, hStart, 0, 0, 0, -1, 0 }); q.push({ H(start.x, start.z, hStart), (int)N.size() - 1 });
        }
        int nearTry = 0;
        while (!q.empty() && (int)N.size() < o.maxNodes) {
            const int i = q.top().second; q.pop(); ++expanded;
            const Node a = N[i];
            const float dg = hypotf(a.x - goal.x, a.z - goal.z);
            if (dg < std::max(150.0f, 5 * o.rMin) || (++nearTry % 4000) == 0) if (Finish(i, out)) return true;
            const float L = ds;
            for (float k : ks) {
                float h1, cost; bool wet;
                if (!Walk(a.x, a.z, a.th, k, L, a.h, i, a.s, -1, 0, h1, cost, wet)) continue;
                cost += L * (k != 0 ? o.wCurv * fabsf(k) * o.rMin : 0) + o.wDk * o.rMin * fabsf(k - a.k);
                float x = a.x, z = a.z, th = a.th; Advance(x, z, th, k, L);
                const float gn = a.g + cost; const uint64_t id = key(x, z, th, h1) | (wet ? 1ull << 63 : 0);
                auto f = best.find(id); if (f != best.end() && f->second <= gn) continue;
                best[id] = gn;
                N.push_back({ x, z, th, h1, gn, a.s + L, k, i, (char)(wet ? 1 : 0) });
                q.push({ gn + H(x, z, h1), (int)N.size() - 1 });
            }
            // tunnels (when allowed): straight on into the hill, where the ground covers it
            if (o.tunnels && a.k == 0 && a.type == 0 && g.at(a.x + cosf(a.th) * 60, a.z + sinf(a.th) * 60) - a.h > 8)
                for (float TL = 96; TL <= 300; TL += 48) {
                    const float x = a.x + cosf(a.th) * TL, z = a.z + sinf(a.th) * TL; const int c = g.idx(x, z); if (c < 0 || (g.f[c] & 1)) continue;
                    const float ge = g.at(x, z); if (ge < o.waterY || fabsf(ge - a.h) > o.gMax * TL) continue;
                    float cover = 0; bool ok = true;
                    for (float t = 12; t < TL && ok; t += 12) { const float gy = g.at(a.x + cosf(a.th) * t, a.z + sinf(a.th) * t), line = a.h + (ge - a.h) * t / TL;
                        ok = gy >= line - 1 && gy >= o.waterY; if (t > 30 && TL - t > 30) cover = std::max(cover, gy - line); }
                    if (!ok || cover < 10) continue;
                    N.push_back({ x, z, a.th, ge, a.g + TL * (1 + o.tunnelW), a.s + TL, 0, i, 2 });
                    q.push({ N.back().g + H(x, z, ge), (int)N.size() - 1 });
                }
        }
        return false;
    }
};

// ---------------------------------------------------------------------------------------------------------------- pieces
struct Piece { float ax, az, bx, bz, ath, bth, ay, by; bool curve, bridge, tunnel; float level = NAN; };   // level: both ends at this height (a station)

// moves -> pieces: equal curvature joined, arcs cut to 30 m, straights to 80 m, a bridge one straight piece
inline void Pieces(const std::vector<Move>& M, std::vector<Piece>& out) {
    size_t i = 0;
    while (i < M.size()) {
        size_t j = i + 1; float len = M[i].len;
        while (j < M.size() && M[j].type == M[i].type && M[j].type != 2 && fabsf(M[j].k - M[i].k) < 1e-6f) len += M[j++].len;
        const Move& a = M[i];
        const int n = a.type != 0 ? 1 : std::max(1, (int)ceilf(len / (a.k != 0 ? 30.0f : 80.0f) - 0.01f));
        auto hAt = [&](float t) { float acc = 0; for (size_t m = i; m < j; ++m) { if (t <= acc + M[m].len + 0.01f) return M[m].h0 + (M[m].h1 - M[m].h0) * std::clamp((t - acc) / std::max(0.01f, M[m].len), 0.0f, 1.0f); acc += M[m].len; } return M[j - 1].h1; };
        float x = a.x, z = a.z, th = a.th;
        for (int q = 1; q <= n; ++q) {
            const float ax = x, az = z, ath = th;
            x = a.x; z = a.z; th = a.th; Advance(x, z, th, a.k, len * q / n);
            out.push_back({ ax, az, x, z, ath, th, hAt(len * (q - 1) / n), hAt(len * q / n), a.k != 0 && a.type == 0, a.type == 1, a.type == 2 });
        }
        i = j;
    }
}

// the joints of a line d metres to the left of the pieces (i = P.size(): the last piece's end)
inline void Joint(const std::vector<Piece>& P, size_t i, float d, float& x, float& z) {
    const bool end = i == P.size(); const Piece& p = P[end ? i - 1 : i]; const float th = end ? p.bth : p.ath;
    x = (end ? p.bx : p.ax) - sinf(th) * d; z = (end ? p.bz : p.az) + cosf(th) * d;
}
// the road's height along the finished line: smooth, within the grade, near the ground where it can be; gy: the ground
// at each joint (P.size() + 1)
inline void Profile(const Opt& o, std::vector<Piece>& P, const std::vector<float>& gy) {
    if (P.empty()) return;
    const size_t n = P.size() + 1;
    std::vector<float> h(n), L(n, 0); std::vector<char> fix(n, 0);
    const float low = o.waterY + 0.3f;
    for (size_t i = 0; i < n; ++i) {
        h[i] = i < P.size() ? P[i].ay : P.back().by;
        if (i) L[i] = std::max(1.0f, hypotf(P[i - 1].bx - P[i - 1].ax, P[i - 1].bz - P[i - 1].az));
    }
    auto hold = [&](size_t i, float v) { fix[i] = 1; h[i] = v; };
    h[0] = std::max(gy[0], low); h[n - 1] = std::max(gy[n - 1], low);   // the ends on the ground unless the grade asks
    for (size_t i = 0; i < P.size(); ++i) {
        if (P[i].bridge) { hold(i, std::max(gy[i], low)); hold(i + 1, std::max(gy[i + 1], low)); }
        if (P[i].tunnel) { hold(i, gy[i] + o.portal); hold(i + 1, gy[i + 1] + o.portal); }
    }
    for (size_t i = 0; i < P.size(); ++i) if (!std::isnan(P[i].level)) { hold(i, P[i].level); hold(i + 1, P[i].level); }
    for (int it = 0; it < 200; ++it) {
        for (size_t i = 1; i + 1 < n; ++i) if (!fix[i]) {
            const float wl = 1 / L[i], wr = 1 / L[i + 1];
            const float mean = (h[i - 1] * wl + h[i + 1] * wr) / (wl + wr);
            h[i] = std::clamp(0.55f * h[i] + 0.35f * mean + 0.10f * gy[i], gy[i] - o.maxCut, gy[i] + o.maxFill);
        }
    }
    for (int it = 0; it < 6; ++it) {            // the grade last: it wins over cut and fill
        for (size_t i = 1; i < n; ++i) if (!fix[i]) h[i] = std::clamp(h[i], h[i - 1] - o.gMax * L[i], h[i - 1] + o.gMax * L[i]);
        for (size_t i = n - 1; i-- > 0;) if (!fix[i]) h[i] = std::clamp(h[i], h[i + 1] - o.gMax * L[i + 1], h[i + 1] + o.gMax * L[i + 1]);
    }
    for (size_t i = 0; i < P.size(); ++i) { P[i].ay = h[i]; P[i].by = h[i + 1]; }
}

// the line d metres to the left: arcs stay arcs round the same centres
inline std::vector<Piece> Offset(const std::vector<Piece>& P, float d) {
    std::vector<Piece> o = P;
    for (auto& p : o) { p.ax -= sinf(p.ath) * d; p.az += cosf(p.ath) * d; p.bx -= sinf(p.bth) * d; p.bz += cosf(p.bth) * d; }
    return o;
}
}

#pragma once
// Route geometry (user 2026-12-12: "beautiful serpentines up the mountains, soft turns, no squiggles"): a Hybrid A* over
// straights and arcs that carries the road's own height, so the path is born with turns of the radius asked, a grade
// within the limit and switchbacks up slopes. No game calls: the mod and tools/route_test.cpp feed it a grid.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <queue>
#include <unordered_map>
#include <vector>
#include <functional>

namespace rc {
inline void (*dbg)(const char*, ...) = nullptr;     // the mod sets its log here (steps tried, by leg)
constexpr float kPi = 3.14159265f;

struct Grid {                                   // the map round one leg
    float x0 = 0, z0 = 0, cell = 8; int W = 0, H = 0;
    std::vector<float> h;                       // terrain height, W x H
    std::vector<unsigned char> f;               // 1: blocked (building, bridge, road bend for rail), 2: a road / track here, 4: wires, pipes, paths
    std::vector<unsigned char> dir;             // another line's direction here: 1 + degrees (0..179), 255: two ways meet, 0: none
    int idx(float x, float z) const { int i = (int)lroundf((x - x0) / cell), j = (int)lroundf((z - z0) / cell); return i < 0 || j < 0 || i >= W || j >= H ? -1 : j * W + i; }
    float at(float x, float z) const {          // bilinear
        const float fx = std::clamp((x - x0) / cell, 0.0f, W - 1.001f), fz = std::clamp((z - z0) / cell, 0.0f, H - 1.001f);
        const int i = (int)fx, j = (int)fz; const float u = fx - i, v = fz - j; const float* p = &h[(size_t)j * W + i];
        return (p[0] * (1 - u) + p[1] * u) * (1 - v) + (p[W] * (1 - u) + p[W + 1] * u) * v;
    }
};

struct Pose { float x, z, th; };                // th: NAN = any heading

struct Opt {
    float rMinFloor = 0;                        // the radius may be eased down to this when no way is found (0: not eased)
    float rMin = 35, gMax = 0.08f, maxCut = 8, maxFill = 8, waterY = 0.5f;
    float side = 0;                             // the parallel line, m to the left (0: none): it must be free and dry too
    float sep = 40;                             // axis distance to the route's own earlier legs
    bool bridges = true, tunnels = false;
    bool deep = false;                          // any depth (heights told apart by themselves, not by the ground)
    float arcMaxLen = 90, arcMaxTurn = 1.75f;   // one arc piece at most this long / turning this much (game: one 180 deg piece of 470 m built on both road and rail, in game 2026-12-14)
    float fillCap = 10;                         // no bank higher than this, ever (user 2026-12-13): deeper - a bridge or the way down and up
    float viaductW = 3;                         // what a metre of bridge over dry land costs beside road
    float tDepth = 8;                           // a straight cut deeper than this for 80 m becomes a tunnel
    bool cross = false;                         // the route may cross itself on one level (only when there is no other way)
    float tEnd = 4;                              // a made tunnel starts and ends where the track is this deep under the ground
    bool deepTunnels = false;                   // the deepest search steps make tunnel nodes and refuse bends deep in the hill (railways: a road pair found a 20 % route with them, 2026-12-15)
    float wDeepCut = 1.0f;                     // deep mode: extra cost per metre for each metre of cut over tDepth (a trench that deep is a tunnel's work)
    float mouthHigh = 3.6f;                     // the ground over the low side of a tunnel mouth, at least (else the game refuses 'tunnel above terrain', 1120)
    float portal = -4;                           // tunnel ends: metres under the ground
    float wCut = 1.0f, wSlope = 20, wCurv = 0.4f, wDk = 40, roadW = 5, wireW = 0.7f, waterW = 6, tunnelW = 3, noise = 0.08f, greed = 2.0f;
    unsigned seed = 1;
    int maxNodes = 1500000;
    const std::atomic<bool>* stop = nullptr;    // set by the caller's thread: the search gives up
    float cellK = 14; int headK = 24;          // search states closer than this (and in height) are one
};

struct Move { float x, z, th, k, len, h0, h1; char type; bool via = false; };   // from (x, z, th), curvature, length; type 0 road, 1 wet (bridge), 2 tunnel; via: passes the point
struct Sample { float x, z, h, s; };            // points of the legs already routed, s: metres along the route

inline void Advance(float& x, float& z, float& th, float k, float len) {
    if (fabsf(k) < 1e-6f) { x += cosf(th) * len; z += sinf(th) * len; return; }
    const float t1 = th + k * len;
    x += (sinf(t1) - sinf(th)) / k; z += (cosf(th) - cosf(t1)) / k; th = t1;
}
inline float Wrap(float a) { return remainderf(a, 2 * kPi); }

struct Past {                                   // spatial hash of earlier legs
    std::unordered_map<uint64_t, std::vector<Sample>> m;
    float total = 0;                            // length of the route so far
    static uint64_t key(int i, int j) { return ((uint64_t)(uint32_t)i << 32) | (uint32_t)j; }
    void add(const Sample& s) { m[key((int)floorf(s.x / 32), (int)floorf(s.z / 32))].push_back(s); }
    bool near(float x, float z, float h, float sep, float along, float back, bool cross) const {   // (the last 'back' metres are the way itself)
        if (m.empty()) return false;
        const int i = (int)floorf(x / 32), j = (int)floorf(z / 32), r = (int)(sep / 32) + 1;
        for (int a = i - r; a <= i + r; ++a) for (int b = j - r; b <= j + r; ++b) {
            auto f = m.find(key(a, b)); if (f == m.end()) continue;
            for (auto& s : f->second) if (along - s.s >= back && hypotf(x - s.x, z - s.z) < sep && (!cross || fabsf(h - s.h) > 1.5f)) return true;   // (loops and crossroads at waypoints, 2026-12-12)
        }
        return false;
    }
};

// ---------------------------------------------------------------------------------------------------------------- search
struct Finder {
    const Grid& g; const Opt& o; const Past& past;
    struct Node { float x, z, th, h, g, s, k; int parent; char type; char passed = 0; };
    std::vector<Node> N;
    Pose start, goal; float hStart = 0, hGoal = NAN; float ds = 24;
    bool useVia = false; Pose via{}; float viaTol = 20; bool hit = false;   // a point passed on the way (hit: by the last Walk)
    std::vector<float> D, Dv; int DW = 0, DH = 0; float Dc = 32;   // distance to the goal round obstacles, climbing included
    std::vector<float> nz; int NW = 0;                          // seeded noise
    int expanded = 0; int why[10] = {};            // why Walk refused, counted (diagnostics): 1 off the grid / house, 2 along a line, 3 water, 4 steep, 5 cut or fill, 6 bridge shape, 7 own way
    Finder(const Grid& g_, const Opt& o_, const Past& p_) : g(g_), o(o_), past(p_) {}

    float Noise(float x, float z) const {
        if (nz.empty()) return 0;               // (evening only: no variant noise)
        const float fx = std::max(0.0f, (x - g.x0) / 80), fz = std::max(0.0f, (z - g.z0) / 80); const int i = (int)fx, j = (int)fz; const float u = fx - i, v = fz - j;
        const float* p = &nz[(size_t)j * NW + i];
        return ((p[0] * (1 - u) + p[1] * u) * (1 - v) + (p[NW] * (1 - u) + p[NW + 1] * u) * v - 0.5f) * 2 * o.noise;
    }
    // one primitive from (x, z, th) at height h; h1, cost, wet out. toGoal >= 0: metres left after it to the goal, whose
    // height must still be reachable.
    bool Walk(float x, float z, float th, float k, float len, float h, int parent, float sAt, float toGoal, float hTo,
              float& h1, float& cost, bool& wet) {
        const int n = std::max(2, (int)ceilf(len / 8)); const float dl = len / n;
        cost = 0; wet = false; hit = false; float hh = h;
        // (the start point counts too: a move ending wet with a dry-looking one after it left a bridge ending in the river)
        if (g.at(x, z) < o.waterY || (o.side != 0 && g.at(x - sinf(th) * o.side, z + cosf(th) * o.side) < o.waterY)) { if (!o.bridges) { ++why[3]; return false; } wet = true; }
        const bool afterWet = parent >= 0 && N[parent].type == 1;
        for (int i = 1; i <= n; ++i) {
            float px = x, pz = z, pt = th; Advance(px, pz, pt, k, dl * i);
            if (useVia && hypotf(px - via.x, pz - via.z) < viaTol) hit = true;
            const float lx = px - sinf(pt) * o.side, lz = pz + cosf(pt) * o.side;
            const int c = g.idx(px, pz), c2 = o.side != 0 ? g.idx(lx, lz) : c;
            if (c < 0 || c2 < 0 || (g.f[c] & 1) || (g.f[c2] & 1)) { ++why[1]; return false; }
            // another line is crossed, never ridden along (under 45 deg to it) nor entered where two of them meet
            if (!g.dir.empty()) for (int q : { c, c2 }) { const int ld = g.dir[q]; if (ld == 255 || (ld && fabsf(cosf(pt - (ld - 1) * kPi / 180)) > 0.707f)) { ++why[2]; return false; } }
            const float gy = g.at(px, pz), gy2 = o.side != 0 ? g.at(lx, lz) : gy;
            const bool w = gy < o.waterY || gy2 < o.waterY;
            if (w) { if (!o.bridges) { ++why[3]; return false; } wet = true; }
            const float remain = toGoal < 0 ? -1.0f : toGoal + len - dl * i;
            float nh = w ? std::max(hh, o.waterY + 0.5f) : std::clamp(gy, hh - o.gMax * dl, hh + o.gMax * dl);
            if (remain >= 0) nh = std::clamp(nh, hTo - o.gMax * remain, hTo + o.gMax * remain);
            if (fabsf(nh - hh) > o.gMax * dl * 1.3f + 0.05f) { ++why[4]; return false; }
            const float cut = gy - nh, fill = nh - gy;
            // (at the very ends the road meets the ground as it is)
            const bool nearEnd = hypotf(px - start.x, pz - start.z) < 40 || hypotf(px - goal.x, pz - goal.z) < 40;
            if (!w && !nearEnd && ((!o.deep && cut > (o.tunnels ? std::max(o.maxCut, 1 - o.portal) : o.maxCut)) || fill > o.maxFill)) { ++why[5]; return false; }   // (cut: out of a tunnel mouth)
            // the bench across the slope: ground 8 m aside against the road's height (a shelf cut into a steep side)
            float cross = 0;
            if (!w) for (float a : { -8.0f, 8.0f }) cross += fabsf(g.at(px - sinf(pt) * a, pz + cosf(pt) * a) - nh);
            const float d = w ? 0 : (fabsf(cut) + 0.25f * cross) / 5, gr = fabsf(nh - hh) / dl;
            if (o.deep && o.deepTunnels && o.tunnels && !w && cut > o.tDepth) { if (k != 0 && !nearEnd) { ++why[5]; return false; }      // (a bend deep in the hill cannot be a tunnel: it stays a trench)
                cost += dl * o.wDeepCut * (cut - o.tDepth); }
            cost += dl * (1 + o.wCut * d * d * 0.5f + o.wSlope * gr * gr + ((g.f[c] & 2) ? o.roadW : 0) + ((g.f[c] & 4) ? o.wireW : 0) + (w ? o.waterW : 0) + Noise(px, pz));
            hh = nh;
        }
        // a bridge is straight, and so is the way onto and off it
        if (wet && (k != 0 || (parent >= 0 && N[parent].k != 0))) { ++why[6]; return false; }
        if (afterWet && !wet && k != 0) { ++why[6]; return false; }
        // own earlier way: the legs before this one, and this leg beyond the last 2.5 R
        float ex = x, ez = z, et = th; Advance(ex, ez, et, k, len);
        const float back = std::max(3.2f * o.rMin, o.sep * 2);
        if (past.near(ex, ez, hh, o.sep, past.total + sAt + len, back, o.cross)) { ++why[7]; return false; }
        for (int j = parent; j >= 0;) {
            const Node& m = N[j]; float d = hypotf(ex - m.x, ez - m.z);
            if (m.parent >= 0 && m.s - N[m.parent].s > 40) {      // a tunnel / viaduct is a long stretch with a node at each end only
                const Node& p = N[m.parent]; const float dx = m.x - p.x, dz = m.z - p.z, t = std::clamp(((ex - p.x) * dx + (ez - p.z) * dz) / std::max(1.0f, dx * dx + dz * dz), 0.0f, 1.0f);
                d = hypotf(ex - p.x - dx * t, ez - p.z - dz * t);
            }
            if (sAt + len - m.s > back) {
                const float need = o.sep + std::min(30.0f, 1.5f * fabsf(hh - m.h));
                if (d < need) { ++why[7]; return false; }
            }
            int skip = std::max(1, (int)((d - o.sep - 30) / ds));    // (the way cannot close in faster than ds a node)
            while (skip-- && j >= 0) { j = N[j].parent; if (j >= 0 && N[j].parent >= 0 && N[j].s - N[N[j].parent].s > 40) break; }
        }
        h1 = hh; return true;
    }

    void BuildField(const Pose& to, std::vector<float>& D) {
        DW = (int)((g.W - 1) * g.cell / Dc) + 1; DH = (int)((g.H - 1) * g.cell / Dc) + 1;
        D.assign((size_t)DW * DH, 1e30f);
        std::vector<float> hy((size_t)DW * DH); std::vector<char> blk((size_t)DW * DH, 0);
        for (int j = 0; j < DH; ++j) for (int i = 0; i < DW; ++i) {
            const float x = g.x0 + i * Dc, z = g.z0 + j * Dc; const int c = g.idx(x, z);
            hy[(size_t)j * DW + i] = g.at(x, z);
            blk[(size_t)j * DW + i] = c < 0 || (g.f[c] & 1) || (!o.bridges && g.at(x, z) < o.waterY);
        }
        typedef std::pair<float, int> QE; std::priority_queue<QE, std::vector<QE>, std::greater<QE>> q;
        const int gi = std::clamp((int)lroundf((to.x - g.x0) / Dc), 0, DW - 1), gj = std::clamp((int)lroundf((to.z - g.z0) / Dc), 0, DH - 1);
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
                const float cost = L + (o.deep ? 0.0f : std::max(0.0f, dh - o.gMax * L) / o.gMax * 0.6f) + (hy[n] < o.waterY ? L * o.waterW : 0);
                if (d + cost < D[n]) { D[n] = d + cost; q.push({ d + cost, n }); }
            }
        }
    }
    float H(float x, float z, float h, bool passed) const {
        const bool pre = useVia && !passed; const Pose& to = pre ? via : goal; const std::vector<float>& F = pre ? Dv : D;
        const int i = std::clamp((int)lroundf((x - g.x0) / Dc), 0, DW - 1), j = std::clamp((int)lroundf((z - g.z0) / Dc), 0, DH - 1);
        float d = F[(size_t)j * DW + i]; if (d > 1e29f) d = hypotf(x - to.x, z - to.z);
        d = std::max(d - Dc, hypotf(x - to.x, z - to.z));
        if (pre) {   // and on from the point, as far as the goal's field says (water and climbing included, else passing it looked dear)
            const int vi = std::clamp((int)lroundf((via.x - g.x0) / Dc), 0, DW - 1), vj = std::clamp((int)lroundf((via.z - g.z0) / Dc), 0, DH - 1);
            const float on = D[(size_t)vj * DW + vi]; d += on > 1e29f ? hypotf(goal.x - via.x, goal.z - via.z) : on; }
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
    // must: points the line has to keep passing within viaTol (the user's waypoints, when whole legs are evened together)
    void Smooth(std::vector<Move>& M, const std::vector<Pose>& must = {}) {
        auto passes = [&](const std::vector<Move>& q, const Pose& p) {
            for (auto& m : q) for (int k = 0; k <= 4; ++k) { float x = m.x, z = m.z, th = m.th; Advance(x, z, th, m.k, m.len * k / 4); if (hypotf(x - p.x, z - p.z) < viaTol + 3) return true; }
            return false; };
        auto turnCost = [&](float prev, const std::vector<Move>& q, float next, bool hasNext) {
            float c = 0, k = prev; for (auto& m : q) { c += o.wDk * o.rMin * fabsf(m.k - k) + (m.k != 0 ? o.wCurv * fabsf(m.k) * o.rMin * m.len : 0); k = m.k; }
            return c + (hasNext ? o.wDk * o.rMin * fabsf(next - k) : 0); };
        for (int window : { 24, 14, 8, 4 }) for (size_t i = 0; i + 1 < M.size(); ++i) {
            const size_t j = std::min(M.size(), i + window); if (j - i < 2) continue;
            bool road = true; for (size_t q = i; q < j; ++q) road = road && M[q].type == 0 && (!must.empty() || !M[q].via); if (!road) continue;   // (the passed point stays)
            std::vector<Pose> keep; if (!must.empty()) { const std::vector<Move> old_(M.begin() + i, M.begin() + j); for (auto& p : must) if (passes(old_, p)) keep.push_back(p); }
            N.clear(); N.push_back({ M[0].x, M[0].z, M[0].th, M[0].h0, 0, 0, 0, -1, 0 });
            for (size_t q = 0; q < i; ++q) { float x = M[q].x, z = M[q].z, th = M[q].th; Advance(x, z, th, M[q].k, M[q].len);
                N.push_back({ x, z, th, M[q].h1, 0, N.back().s + M[q].len, M[q].k, (int)q, (char)M[q].type }); }
            const Node a = N.back(); const int root = (int)N.size() - 1;
            // (towards where the next move starts: aiming at the replaced end let small misses add up to 0.5 m gaps)
            Pose to{ M[j - 1].x, M[j - 1].z, M[j - 1].th }; { float th = to.th; Advance(to.x, to.z, th, M[j - 1].k, M[j - 1].len); to.th = th; }
            if (j < M.size()) to = { M[j].x, M[j].z, M[j].th };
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
                    float turned = 0; for (auto& sg : segs) turned += fabsf(sg.k * sg.len);
                    if (!ok || segs.empty() || total > oldLen * 1.02f + 1 || turned > kPi * 1.5f) continue;
                    N.resize(root + 1); std::vector<Move> mv; int parent = root; float x = a.x, z = a.z, th = a.th, h = a.h, s0 = a.s, left = total, cost = 0;
                    for (auto& sg : segs) { const int n = std::max(1, (int)ceilf(sg.len / ds));
                        for (int q = 0; q < n && ok; ++q) { const float L = sg.len / n; left -= L; float h1, cc; bool wet;
                            ok = Walk(x, z, th, sg.k, L, h, parent, s0, left, hTo, h1, cc, wet) && !wet; if (!ok) break;
                            mv.push_back({ x, z, th, sg.k, L, h, h1, 0 }); Advance(x, z, th, sg.k, L); h = h1; s0 += L; cost += cc;
                            N.push_back({ x, z, th, h, 0, s0, sg.k, parent, 0 }); parent = (int)N.size() - 1; }
                        if (!ok) break; }
                    if (!ok || hypotf(x - to.x, z - to.z) > 0.15f || fabsf(Wrap(th - to.th)) > 0.004f || fabsf(h - hTo) > 1.0f) continue;
                    bool lost = false; for (auto& p : keep) lost = lost || !passes(mv, p); if (lost) continue;
                    cost += turnCost(prevK, mv, nextK, j < M.size());
                    if (cost < bestC) { bestC = cost; best = mv; }
                }
            }
            if (!best.empty()) { M.erase(M.begin() + i, M.begin() + j); M.insert(M.begin() + i, best.begin(), best.end()); }
        }
    }
    // maxTotal: a way longer than this is only kept as the fallback (rejNode): the first analytic way to the goal used to be taken as it came - from a free start
    // heading that was a ring round the start (860 m for 340 m), from a switch's forced heading a loop (user 2026-12-15)
    int rejNode = -1, rejAt = 0; float rejTotal = 1e9f; bool strictFin = false;
    bool Finish(int ni, std::vector<Move>& out, float maxTotal = 1e9f) {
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
            float turned = 0; for (auto& s : segs) turned += fabsf(s.k * s.len);
            if (turned > kPi * 1.5f) ok = false;   // (a full circle on the way: 2026-12-12)
            if (!ok || segs.empty() || total > 14 * o.rMin || fabsf(hGoal - a.h) > o.gMax * total + 0.5f) continue;
            if (total > maxTotal) { if (rejNode < 0) rejAt = expanded; if (total < rejTotal) { rejTotal = total; rejNode = ni; } continue; }
            const size_t keep = N.size(); int parent = ni; float x = a.x, z = a.z, th = a.th, h = a.h, s = a.s, left = total;
            for (auto& sg : segs) {
                const int n = std::max(1, (int)ceilf(sg.len / ds));
                for (int q = 0; q < n && ok; ++q) {
                    const float L = sg.len / n; left -= L; float h1, cost; bool wet;
                    ok = Walk(x, z, th, sg.k, L, h, parent, s, left, hGoal, h1, cost, wet);
                    if (!ok) break;
                    Advance(x, z, th, sg.k, L); h = h1; s += L;
                    N.push_back({ x, z, th, h, 0, s, sg.k, parent, (char)(wet ? 1 : 0), (char)(N[parent].passed || hit) }); parent = (int)N.size() - 1;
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
            if (b.type == 2) { out.push_back({ a.x, a.z, a.th, 0, hypotf(b.x - a.x, b.z - a.z), a.h, b.h, 2, false }); continue; }
            out.push_back({ a.x, a.z, a.th, b.k, b.s - a.s, a.h, b.h, b.type, b.passed && !a.passed });
        }
    }

    // a tunnel from node i: not right after another one (the way could not get from one mouth's depth to the next's) and
    // not over or under the route itself
    bool TunnelRoom(int i, const Node& a, float TL, float he, bool mouth = true) const {
        for (int j = i; mouth && j >= 0 && a.s - N[j].s < 10 / o.gMax; j = N[j].parent) if (N[j].type == 2) return false;
        const float back = std::max(3.2f * o.rMin, o.sep * 2);
        for (float t = 24; t < TL + 24; t += 24) {
            const float u = std::min(t, TL), x = a.x + cosf(a.th) * u, z = a.z + sinf(a.th) * u;
            if (past.near(x, z, a.h + (he - a.h) * u / TL, o.sep, past.total + a.s + u, back, o.cross)) return false;
            for (int j = i; j >= 0; j = N[j].parent) if (a.s + u - N[j].s > back && hypotf(x - N[j].x, z - N[j].z) < o.sep) return false;
        }
        return true;
    }

    bool Run(std::vector<Move>& out) {
        ds = std::clamp(o.rMin * 0.6f, 20.0f, 32.0f);
        NW = (int)((g.W - 1) * g.cell / 80) + 3; nz.resize((size_t)NW * ((int)((g.H - 1) * g.cell / 80) + 3));
        unsigned rs = o.seed * 2654435761u + 17; for (auto& v : nz) { rs = rs * 1664525u + 1013904223u; v = (rs >> 8) / 16777216.0f; }
        if (std::isnan(hGoal)) hGoal = std::max(g.at(goal.x, goal.z), o.waterY + 0.5f);
        BuildField(goal, D); if (useVia) BuildField(via, Dv);
        const float ks[5] = { 0, 1 / o.rMin, -1 / o.rMin, 0.4f / o.rMin, -0.4f / o.rMin };
        const float cellK = o.cellK; const int headK = o.headK;
        typedef std::pair<float, int> QE; std::priority_queue<QE, std::vector<QE>, std::greater<QE>> q;
        std::unordered_map<uint64_t, float> best; best.reserve(1 << 20);
        N.reserve(1 << 20);
        auto key = [&](float x, float z, float th, float h) {
            const int ix = (int)((x - g.x0) / cellK), iz = (int)((z - g.z0) / cellK);
            int it = (int)((Wrap(th) + kPi) / (2 * kPi) * headK) % headK;
            const int hb = o.deep ? (int)lroundf(h / 8) & 255 : std::clamp((int)lroundf((h - g.at(x, z)) / 6) + 2, 0, 4);
            return ((uint64_t)ix << 40) | ((uint64_t)iz << 16) | ((uint64_t)it << 8) | (uint64_t)hb;
        };
        for (int i = 0; i < (std::isnan(start.th) ? 24 : 1); ++i) {
            const float th = std::isnan(start.th) ? i * 2 * kPi / 24 : start.th;
            N.push_back({ start.x, start.z, th, hStart, 0, 0, 0, -1, 0 }); q.push({ H(start.x, start.z, hStart, false), (int)N.size() - 1 });
        }
        int nearTry = 0;
        while (!q.empty() && (int)N.size() < o.maxNodes) {
            if (o.stop && !(expanded & 1023) && *o.stop) return false;
            if (rejNode >= 0 && expanded - rejAt > 200000) break;       // (no better way found in time: the long one)
            const int i = q.top().second; q.pop(); ++expanded;
            const Node a = N[i];
            const float dg = hypotf(a.x - goal.x, a.z - goal.z);
            if ((!useVia || a.passed) && (dg < std::max(150.0f, 5 * o.rMin) || (++nearTry % 4000) == 0)) if (Finish(i, out, strictFin ? 1.1f * std::max(dg, fabsf(hGoal - a.h) / std::max(o.gMax, 0.005f)) + 30 : 1e9f)) return true;
            const float L = ds;
            for (float k : ks) {
                float h1, cost; bool wet;
                if (!Walk(a.x, a.z, a.th, k, L, a.h, i, a.s, -1, 0, h1, cost, wet)) continue;
                cost += L * (k != 0 ? o.wCurv * fabsf(k) * o.rMin : 0) + o.wDk * o.rMin * fabsf(k - a.k);
                float x = a.x, z = a.z, th = a.th; Advance(x, z, th, k, L);
                const char passed = a.passed || hit; const float gn = a.g + cost; const uint64_t id = key(x, z, th, h1) | (wet ? 1ull << 63 : 0) | (passed ? 1ull << 62 : 0);
                auto f = best.find(id); if (f != best.end() && f->second <= gn) continue;
                best[id] = gn;
                N.push_back({ x, z, th, h1, gn, a.s + L, k, i, (char)(wet ? 1 : 0), passed });
                q.push({ gn + H(x, z, h1, passed != 0), (int)N.size() - 1 });
            }
            // tunnels (when allowed): straight on into the hill, where the ground covers it
            // (only from the ground down: started on an embankment, its mouth 4 m under the ground was a step in the road)
            if (o.tunnels && (!o.deep || o.deepTunnels) && a.k == 0 && a.type == 0 && a.h - g.at(a.x, a.z) < 1 && g.at(a.x + cosf(a.th) * 60, a.z + sinf(a.th) * 60) - a.h > 8)
                for (float TL = 96; TL <= 900; TL += TL < 300 ? 48.0f : 96.0f) {
                    const float x = a.x + cosf(a.th) * TL, z = a.z + sinf(a.th) * TL; const int c = g.idx(x, z); if (c < 0 || (g.f[c] & 1)) continue;
                    // (the far mouth is under the ground: the way goes on from there - climbing out from the ground's
                    // height it was steeper than the limit, 9.6 % for 8 %)
                    const float ge = g.at(x, z), he = ge + o.portal; if (ge < o.waterY || fabsf(he - a.h) > o.gMax * TL) continue;
                    const float run = std::max(60.0f, 6 / o.gMax);   // (room to get from the ground at an end down to the mouth)
                    if (hypotf(x - goal.x, z - goal.z) < run || hypotf(a.x - start.x, a.z - start.z) < run) continue;
                    float cover = 0; bool ok = TunnelRoom(i, a, TL, he);
                    for (float t = 12; t < TL && ok; t += 12) { const float gy = g.at(a.x + cosf(a.th) * t, a.z + sinf(a.th) * t), line = a.h + (he - a.h) * t / TL;
                        ok = gy >= line - 1 && gy >= o.waterY; if (t > 30 && TL - t > 30) cover = std::max(cover, gy - line); }
                    if (!ok || cover < 10) continue;
                    N.push_back({ x, z, a.th, he, a.g + TL * (1 + o.tunnelW), a.s + TL, 0, i, 2, a.passed });
                    q.push({ N.back().g + H(x, z, he, a.passed != 0), (int)N.size() - 1 });
                }
            // viaducts (user 2026-12-13: "a bridge, or down and up by serpentines - not a 100 m bank"): straight on over a
            // valley the road cannot follow, from the ground to the ground
            if (o.bridges && a.k == 0 && a.type == 0 && fabsf(a.h - g.at(a.x, a.z)) < 3 && (a.h - g.at(a.x + cosf(a.th) * 60, a.z + sinf(a.th) * 60) > o.maxFill || a.h - g.at(a.x + cosf(a.th) * 120, a.z + sinf(a.th) * 120) > o.maxFill))
                for (float TL = 96; TL <= 900; TL += TL < 300 ? 48.0f : 96.0f) {
                    const float x = a.x + cosf(a.th) * TL, z = a.z + sinf(a.th) * TL; const int c = g.idx(x, z); if (c < 0 || (g.f[c] & 1)) continue;
                    const float ge = g.at(x, z), he = std::clamp(ge, a.h - o.gMax * TL, a.h + o.gMax * TL); if (ge < o.waterY || fabsf(ge - he) > 2) continue;       // (both ends on the ground)
                    bool ok = TunnelRoom(i, a, TL, he, false); float depth = 0;
                    for (float t = 12; t < TL && ok; t += 12) {
                        const float px = a.x + cosf(a.th) * t, pz = a.z + sinf(a.th) * t, under = a.h + (he - a.h) * t / TL - g.at(px, pz); const int cu = g.idx(px, pz);
                        ok = cu >= 0 && !(g.f[cu] & 1) && under > -2 && (g.dir.empty() || !g.dir[cu] || under >= 10);     // (10 m over a road under it)
                        depth = std::max(depth, under);
                    }
                    if (!ok || depth < o.maxFill) continue;
                    N.push_back({ x, z, a.th, he, a.g + TL * (1 + o.viaductW), a.s + TL, 0, i, 1, a.passed });
                    q.push({ N.back().g + H(x, z, he, a.passed != 0), (int)N.size() - 1 });
                }
        }
        return rejNode >= 0 && Finish(rejNode, out);       // (nothing better: the long way found first)
    }
};

// ---------------------------------------------------------------------------------------------------------------- pieces
struct Piece { float ax, az, bx, bz, ath, bth, ay, by; bool curve, bridge, tunnel; float level = NAN; bool pin = false; };   // level: both ends at this height (a station); pin: a point of the user's at the far end

// a bend is ONE arc (user 2026-12-14, screenshots: an extra node inside a bend, the curvature jumps there, the track wobbles): the search
// builds bends from curvatures 1/R and 0.4/R and short straights, which Pieces() cannot join. Here consecutive arcs of one turning
// direction (and straights under 40 m between them) become one circular arc tangent to the first piece's heading and ending where the
// group ends, when the end heading stays within 1.7 deg, every old joint within 1.2 m of the circle, the radius not under 0.97 rMin and
// the size under the one-piece limits
inline int MergeTurns(std::vector<Piece>& P, const Opt& o) {
    auto plain = [&](const Piece& q) { return !q.bridge && !q.tunnel && std::isnan(q.level) && !q.pin; };
    auto turnOf = [&](const Piece& q) { return q.curve ? Wrap(q.bth - q.ath) : 0.0f; };
    auto arcLen = [&](const Piece& q) { const float c = hypotf(q.bx - q.ax, q.bz - q.az), t = fabsf(turnOf(q)); return t > 1e-4f ? c * t / (2 * sinf(t / 2)) : c; };
    int merged = 0;
    for (size_t i = 0; i < P.size(); ++i) {
        if (!plain(P[i]) || !P[i].curve || fabsf(turnOf(P[i])) < 0.02f) continue;
        const float sg = turnOf(P[i]) > 0 ? 1.0f : -1.0f;
        size_t best = i; float bestR = 0, bestT = 0; float len = 0, turn = 0;
        for (size_t e = i; e < P.size() && plain(P[e]); ++e) {
            const bool arc = P[e].curve && turnOf(P[e]) * sg > 0.02f, line = !P[e].curve && arcLen(P[e]) < 40;
            if (!arc && !line) break;
            len += arcLen(P[e]); turn += turnOf(P[e]);
            if (len > 3 * o.arcMaxLen || fabsf(turn) > 3 * o.arcMaxTurn) break;     // (a long bend is one circle cut into equal parts below)
            if (!arc || e == i) continue;
            const float th0 = P[i].ath, cx = P[e].bx - P[i].ax, cz = P[e].bz - P[i].az, ch = atan2f(cz, cx), T = 2 * Wrap(ch - th0), chord = hypotf(cx, cz);
            if (dbg) dbg("merge try %d..%d: T %.1f deg, end heading off %.1f deg, len %.0f", (int)i, (int)e, T * 57.3f, Wrap(th0 + T - P[e].bth) * 57.3f, len);
            if (T * sg < 0.03f || fabsf(T) > 3 * o.arcMaxTurn || fabsf(Wrap(th0 + T - P[e].bth)) > 0.03f) continue;     // (a straight after it starts from any heading: the game lays it straight)
            const float R = chord / (2 * sinf(T / 2));                  // signed: positive turns left
            if (fabsf(R) < (o.rMinFloor > 0 ? std::min(o.rMinFloor, o.rMin) : o.rMin) * 0.97f) continue;
            const float ox = P[i].ax - sinf(th0) * R, oz = P[i].az + cosf(th0) * R; float dev = 0;
            for (size_t m = i; m < e; ++m) dev = std::max(dev, fabsf(hypotf(P[m].bx - ox, P[m].bz - oz) - fabsf(R)));
            if (dev > 1.2f) continue;
            best = e; bestR = R; bestT = T;
        }
        if (best == i) continue;
        // one circle; where it is over a piece's limit, equal parts of that same circle (the curvature never jumps)
        const float ay = P[i].ay, by = P[best].by, th0 = P[i].ath, R = bestR, ox = P[i].ax - sinf(th0) * R, oz = P[i].az + cosf(th0) * R;
        const int n = std::max({ 1, (int)ceilf(fabsf(R * bestT) / o.arcMaxLen - 0.01f), (int)ceilf(fabsf(bestT) / o.arcMaxTurn - 0.01f) });
        std::vector<Piece> parts; const Piece first = P[i], last = P[best];
        for (int q = 0; q < n; ++q) {
            Piece m = first; const float f0 = (float)q / n, f1 = (float)(q + 1) / n;
            const float a0 = th0 + bestT * f0, a1 = th0 + bestT * f1;      // headings; the centre is fixed, the point at heading h lies at centre + R * (sin h, -cos h)
            m.ax = q == 0 ? first.ax : ox + R * sinf(a0); m.az = q == 0 ? first.az : oz - R * cosf(a0);
            m.bx = q == n - 1 ? last.bx : ox + R * sinf(a1); m.bz = q == n - 1 ? last.bz : oz - R * cosf(a1);
            m.ath = a0; m.bth = a1; m.ay = ay + (by - ay) * f0; m.by = ay + (by - ay) * f1; m.curve = true; parts.push_back(m); }
        P.erase(P.begin() + i, P.begin() + best + 1); P.insert(P.begin() + i, parts.begin(), parts.end()); i += parts.size() - 1; ++merged;
    }
    return merged;
}
// moves -> pieces: equal curvature joined, arcs cut to 60 m, straights to 80 m, a bridge one straight piece
inline void Pieces(const std::vector<Move>& M, std::vector<Piece>& out, const Opt& o) {
    size_t i = 0;
    while (i < M.size()) {
        size_t j = i + 1; float len = M[i].len;
        while (j < M.size() && M[j].type == M[i].type && M[j].type != 2 && fabsf(M[j].k - M[i].k) < 1e-6f && !(M[j].type == 1 && (M[j].len > 40 || M[i].len > 40))) len += M[j++].len;   // (a viaduct stays one)
        const Move& a = M[i];
        // (a turn is one piece - a joint inside it is a node the game takes for a corner, user 2026-12-14; cut into equal parts
        // only where it is longer / turns more than one piece may)
        const int n = a.type != 0 ? 1 : std::max({ 1, (int)ceilf(len / (a.k != 0 ? o.arcMaxLen : 80.0f) - 0.01f), (int)ceilf(fabsf(a.k) * len / o.arcMaxTurn - 0.01f) });
        auto hAt = [&](float t) { float acc = 0; for (size_t m = i; m < j; ++m) { if (t <= acc + M[m].len + 0.01f) return M[m].h0 + (M[m].h1 - M[m].h0) * std::clamp((t - acc) / std::max(0.01f, M[m].len), 0.0f, 1.0f); acc += M[m].len; } return M[j - 1].h1; };
        float x = a.x, z = a.z, th = a.th;
        for (int q = 1; q <= n; ++q) {
            // (a piece starts exactly where the one before ends: evened stretches meet within 0.15 m)
            const bool join = !out.empty() && hypotf(out.back().bx - x, out.back().bz - z) < 1;
            const float ax = join ? out.back().bx : x, az = join ? out.back().bz : z, ath = th;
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
    hold(0, std::max(gy[0], low)); hold(n - 1, std::max(gy[n - 1], low));   // the ends where the user put them: on the ground
    for (size_t i = 0; i < P.size(); ++i) {
        // (an end on dry land within 2 m of the ground stays at the way's own height: two viaducts 28 m apart, each held
        // to its own bank, made a 16 % step between them)
        if (P[i].bridge) for (size_t e = 0; e < 2; ++e) { const float g = gy[i + e], y = e ? P[i].by : P[i].ay; hold(i + e, g > low + 1 ? std::clamp(y, g - 2, g + 2) : std::max(g, low)); }
    }
    for (size_t i = 0; i < P.size(); ++i) if (!std::isnan(P[i].level)) { hold(i, P[i].level); hold(i + 1, P[i].level); }
    // the room the held joints leave the others: within the grade of each of them
    std::vector<float> lo(n), hi(n);
    auto room = [&]() {
        for (size_t i = 0; i < n; ++i) { lo[i] = fix[i] ? h[i] : -1e9f; hi[i] = fix[i] ? h[i] : 1e9f; }
        for (size_t i = 1; i < n; ++i) { lo[i] = std::max(lo[i], lo[i - 1] - o.gMax * L[i]); hi[i] = std::min(hi[i], hi[i - 1] + o.gMax * L[i]); }
        for (size_t i = n - 1; i-- > 0;) { lo[i] = std::max(lo[i], lo[i + 1] - o.gMax * L[i + 1]); hi[i] = std::min(hi[i], hi[i + 1] + o.gMax * L[i + 1]); }
    };
    room();
    // tunnel mouths: under the ground (deeper stays), but never so low that a point after them is out of the grade's reach
    for (size_t i = 0; i < P.size(); ++i) if (P[i].tunnel) for (size_t e = 0; e < 2; ++e) {
        const size_t j = i + e; if (fix[j]) continue;
        const float v = std::min(e ? P[i].by : P[i].ay, gy[j] + o.portal);
        hold(j, lo[j] <= hi[j] ? std::clamp(v, lo[j], hi[j]) : v); room();
    }
    // the user's points on the way: on the ground too, as far as the grade allows
    for (size_t i = 0; i + 1 < P.size(); ++i) if (P[i].pin && !fix[i + 1] && lo[i + 1] <= hi[i + 1]) { hold(i + 1, std::clamp(std::max(gy[i + 1], low), lo[i + 1], hi[i + 1])); room(); }
    for (int it = 0; it < 200; ++it) {
        for (size_t i = 1; i + 1 < n; ++i) if (!fix[i]) {
            const float wl = 1 / L[i], wr = 1 / L[i + 1];
            const float mean = (h[i - 1] * wl + h[i + 1] * wr) / (wl + wr);
            h[i] = std::clamp(0.55f * h[i] + 0.35f * mean + 0.10f * gy[i], gy[i] - o.maxCut, gy[i] + o.maxFill);
        }
    }
    // the bank's ceiling (user 2026-12-13: a bank of 37 m on a steep winding road): smoothing pulled the hollows up towards the
    // hills round them. No joint higher than the ground + maxFill, nor than the grade allows from a joint that is - the ceiling
    // is as steep as the grade, so the minimum of it and the profile keeps the grade; held joints stay
    {   std::vector<float> ce(n);
        for (size_t i = 0; i < n; ++i) ce[i] = fix[i] ? h[i] : gy[i] + o.maxFill;
        for (size_t i = 1; i < n; ++i) if (!fix[i]) ce[i] = std::min(ce[i], ce[i - 1] + o.gMax * L[i]);
        for (size_t i = n - 1; i-- > 0;) if (!fix[i]) ce[i] = std::min(ce[i], ce[i + 1] + o.gMax * L[i + 1]);
        for (size_t i = 0; i < n; ++i) if (!fix[i]) h[i] = std::min(h[i], ce[i]);
    }
    for (int it = 0; it < 6; ++it) {            // the grade last: it wins over cut and fill
        for (size_t i = 1; i < n; ++i) if (!fix[i]) h[i] = std::clamp(h[i], h[i - 1] - o.gMax * L[i], h[i - 1] + o.gMax * L[i]);
        for (size_t i = n - 1; i-- > 0;) if (!fix[i]) h[i] = std::clamp(h[i], h[i + 1] - o.gMax * L[i + 1], h[i + 1] + o.gMax * L[i + 1]);
        for (size_t i = 0; i < n; ++i) if (!fix[i] && lo[i] <= hi[i]) h[i] = std::clamp(h[i], lo[i], hi[i]);
    }
    for (size_t i = 0; i < P.size(); ++i) { P[i].ay = h[i]; P[i].by = h[i + 1]; }
}

// a mountain is not dug away (user 2026-12-13): a straight stretch cut deeper than tDepth for 80 m or more becomes one
// tunnel, from where it is 4 m under the ground to where it is so again (900 m at most). Call after Profile; gy: the
// ground at each joint; skip: the flags kept beside the pieces (may be null)
// cover: the ground over the straight piece (x, z, heading) - the lowest over both lines of a pair; a tunnel is not made where it
// would come out of the ground between two joints (the game refused a second tunnel 18 m aside: 'tunnel above ground')
inline void Tunnels(const Opt& o, std::vector<Piece>& P, std::vector<float>& gy, std::vector<char>* skip = nullptr,
                    const std::function<float(float, float, float)>& cover = nullptr) {
    if (!o.tunnels) return;
    auto depth = [&](size_t j) { return gy[j] - (j < P.size() ? P[j].ay : P.back().by); };
    for (size_t i = 1; i + 1 < P.size(); ++i) {                 // (never the route's first or last piece)
        if (depth(i) < o.tEnd) continue;
        size_t j = i; float len = 0, deep = 0;                  // joints i .. j: pieces i .. j - 1
        while (j + 1 < P.size() && !P[j].curve && !P[j].bridge && !P[j].tunnel && std::isnan(P[j].level) && (!skip || !(*skip)[j])
               && depth(j + 1) >= o.tEnd && fabsf(Wrap(P[j].ath - P[i].ath)) < 0.02f) {
            const float l = hypotf(P[j].bx - P[j].ax, P[j].bz - P[j].az);
            if (len + l > 900) break;
            if (cover && depth(j) >= 3 && depth(j + 1) >= 3) { bool open = false;       // (near an end the cover is thin by design)
                for (float u = 0; u <= l && !open; u += 8) { const float t = u / std::max(1.0f, l);
                    open = cover(P[j].ax + (P[j].bx - P[j].ax) * t, P[j].az + (P[j].bz - P[j].az) * t, P[j].ath) - (P[j].ay + (P[j].by - P[j].ay) * t) < 2.5f; }
                if (open) break; }
            if (std::max(depth(j), depth(j + 1)) >= o.tDepth) deep += l;
            len += l; ++j;
        }
        if (deep < 80) continue;
        Piece t = P[i]; const Piece& z = P[j - 1];
        t.bx = z.bx; t.bz = z.bz; t.bth = z.bth; t.by = z.by; t.tunnel = true; t.pin = false;
        P[i] = t; P.erase(P.begin() + i + 1, P.begin() + j); gy.erase(gy.begin() + i + 1, gy.begin() + j);
        if (skip) skip->erase(skip->begin() + i + 1, skip->begin() + j);
    }
}
// every tunnel's two mouths (made by the search or by Tunnels). In game 2026-12-15, asked with probes (DistrictPlanner.onepiece, kind 18) on four tunnels of the
// ten-point railway: with the ground over the lower side of a mouth (6 m aside) up to 2.3 m the game said 'tunnel above terrain' (1120) - and at ground level
// too, with two exceptions; from 3.3 m it took them. A mouth with less goes down to mouthHigh; the pieces beside it follow
inline int DeepenMouths(const Opt& o, std::vector<Piece>& P, const std::function<float(float, float, float)>& cover) {
    int n = 0; if (!cover) return 0;
    auto fix = [&](float x, float z, float th, float& y) { const float c = cover(x, z, th) - y; if (c >= o.mouthHigh) return false; y -= o.mouthHigh - c; return true; };
    for (size_t i = 0; i < P.size(); ++i) if (P[i].tunnel) {
        Piece& T = P[i];
        if (fix(T.ax, T.az, T.ath, T.ay)) { if (i > 0 && !P[i - 1].tunnel) P[i - 1].by = T.ay; ++n; }
        if (fix(T.bx, T.bz, T.bth, T.by)) { if (i + 1 < P.size() && !P[i + 1].tunnel) P[i + 1].ay = T.by; ++n; } }
    return n;
}
// a tunnel whose ground cover is under minCover somewhere (over the bore's width, on either line of a pair) is no tunnel: the
// piece becomes straight pieces of 60 m at most, an open cutting (the game refused such tunnels - 'tunnel above ground')
inline int OpenThinTunnels(std::vector<Piece>& P, std::vector<char>* skip, const std::function<float(float, float, float)>& cover, float minCover) {
    int opened = 0;
    for (size_t i = 0; i < P.size(); ++i) {
        if (!P[i].tunnel) continue;
        const Piece t = P[i]; const float L = std::max(1.0f, hypotf(t.bx - t.ax, t.bz - t.az)); bool thin = false; float deepest = 0, lowest = 1e9f;
        for (float u = 0; u <= L; u += 8) { const float f = u / L; if (u < 30 || L - u < 30) continue;    // (the ends come out of the ground)
            const float c = cover(t.ax + (t.bx - t.ax) * f, t.az + (t.bz - t.az) * f, t.ath) - (t.ay + (t.by - t.ay) * f);
            thin = thin || c < minCover; deepest = std::max(deepest, c); lowest = std::min(lowest, c); }
        if (dbg && thin) dbg("thin tunnel %zu: %.0f %.0f -> %.0f %.0f, %.0f m, lowest cover %.1f m, deepest %.1f m", i, t.ax, t.az, t.bx, t.bz, L, lowest, deepest);
        if (!thin || deepest > 25) continue;        // (a cutting over 25 m deep is worse than a tunnel the game may still take)
        const int n = std::max(1, (int)ceilf(L / 60)); std::vector<Piece> parts;
        for (int q = 0; q < n; ++q) { Piece c = t; const float f0 = (float)q / n, f1 = (float)(q + 1) / n;
            c.ax = t.ax + (t.bx - t.ax) * f0; c.az = t.az + (t.bz - t.az) * f0; c.bx = t.ax + (t.bx - t.ax) * f1; c.bz = t.az + (t.bz - t.az) * f1;
            c.ay = t.ay + (t.by - t.ay) * f0; c.by = t.ay + (t.by - t.ay) * f1; c.ath = c.bth = t.ath; c.curve = false; c.tunnel = false; parts.push_back(c); }
        if (dbg) for (auto& c : parts) dbg("  cutting piece %.0f %.0f (y %.1f) -> %.0f %.0f (y %.1f)", c.ax, c.az, c.ay, c.bx, c.bz, c.by);
        P.erase(P.begin() + i); P.insert(P.begin() + i, parts.begin(), parts.end());
        if (skip) { const char k = (*skip)[i]; skip->erase(skip->begin() + i); skip->insert(skip->begin() + i, parts.size(), k); }
        i += parts.size() - 1; ++opened;
    }
    return opened;
}
// a straight stretch on a bank higher than fillCap becomes one bridge, from where the road is on the ground to where it is
// again (900 m at most). Call after Profile, as Tunnels
inline void Viaducts(const Opt& o, std::vector<Piece>& P, std::vector<float>& gy, std::vector<char>* skip = nullptr) {
    if (!o.bridges) return;
    auto fill = [&](size_t j) { return (j < P.size() ? P[j].ay : P.back().by) - gy[j]; };
    auto straight = [&](size_t i) { return !P[i].curve && !P[i].tunnel && std::isnan(P[i].level) && (!skip || !(*skip)[i]); };
    for (size_t i = 0; i < P.size(); ++i) {
        if (!straight(i) || fill(i) > 2) continue;
        size_t j = i, end = i; float len = 0; bool high = false;
        while (j < P.size() && straight(j) && fabsf(Wrap(P[j].ath - P[i].ath)) < 0.02f) {
            len += hypotf(P[j].bx - P[j].ax, P[j].bz - P[j].az); if (len > 900) break;
            ++j; high = high || fill(j) > o.fillCap;
            if (fill(j) <= 2) { if (high) end = j; break; }
        }
        if (end <= i) continue;
        Piece t = P[i]; const Piece& z = P[end - 1];
        t.bx = z.bx; t.bz = z.bz; t.bth = z.bth; t.by = z.by; t.bridge = true; t.pin = false;
        P[i] = t; P.erase(P.begin() + i + 1, P.begin() + end); gy.erase(gy.begin() + i + 1, gy.begin() + end);
        if (skip) skip->erase(skip->begin() + i + 1, skip->begin() + end);
    }
}
// the line d metres to the left: arcs stay arcs round the same centres
inline std::vector<Piece> Offset(const std::vector<Piece>& P, float d) {
    std::vector<Piece> o = P;
    for (auto& p : o) { p.ax -= sinf(p.ath) * d; p.az += cosf(p.ath) * d; p.bx -= sinf(p.bth) * d; p.bz += cosf(p.bth) * d; }
    return o;
}

// a way that comes back to within 0.9 sep of itself after more than pi * sep of track (a loop that crosses its own start): the two lines of a pair ran
// into each other there (user 2026-12-15). A bend of the wanted radius never does: its chord is longer than sep
inline bool SelfOverlap(const std::vector<Move>& part, float sep) {
    std::vector<Sample> q; float s = 0;
    for (auto& m : part) { const int n = std::max(1, (int)(m.len / 6)); for (int i = 0; i < n; ++i) { float x = m.x, z = m.z, th = m.th; Advance(x, z, th, m.k, m.len * i / n); q.push_back({ x, z, 0, s + m.len * i / n }); } s += m.len; }
    for (size_t i = 0; i < q.size(); ++i) for (size_t k = i + 1; k < q.size(); ++k)
        if (q[k].s - q[i].s > kPi * sep && hypotf(q[k].x - q[i].x, q[k].z - q[i].z) < 0.9f * sep) return true;
    return false;
}
// ---------------------------------------------------------------------------------------------------------------- route
struct Stop { float x, z, dir = NAN, level = NAN; int kind = 0; };   // kind 0 routed to, 1 a straight piece, 2 through a station
struct Result { std::vector<Piece> pieces; std::vector<char> skip; int eased = 0, expanded = 0; float gMax = 0, cut = 0; int failed = 0, direct = 0; float rUsed = 1e9f; };   // failed: the stop it did not reach; direct: legs led straight   // eased: 2 deeper earthworks, 3 steeper, 4 much deeper, 5 crosses itself; gMax / cut: the limits used

// The route through its stops. makeGrid(grid, points) fills the map round them; ground(x, z) is the terrain height.
// A free point (no heading given) is found on the way to the next one - so the turn at it suits where the route goes on -
// and passed within 20 m (a forced heading made full circles at waypoints, 2026-12-12).
template <class MakeGrid, class Ground>
bool RouteOnce(const std::vector<Stop>& S, const Opt& o, MakeGrid makeGrid, Ground ground, Result& r, bool lookAhead) {
    Past past; Pose from{ S[0].x, S[0].z, S[0].dir };
    r.gMax = o.gMax; r.cut = o.maxCut;
    auto onGround = [&](float x, float z) { return std::max(ground(x, z), o.waterY + 0.3f); };
    float h0 = onGround(from.x, from.z);
    // the moves of consecutive routed legs, evened together before they become pieces (small S-bends at the points)
    std::vector<Move> run; std::vector<Pose> must; Past runPast; size_t runStop = 0;
    auto flush = [&]() {
        if (run.empty()) return;
        const Stop& w = S[runStop]; const Move& a = run.front(); const Move& b = run.back();
        Pose end{ b.x, b.z, b.th }; Advance(end.x, end.z, end.th, b.k, b.len);
        if (must.size() > 0) {
            std::vector<Pose> pts = must; pts.push_back({ a.x, a.z, a.th }); pts.push_back(end);
            Grid grid; makeGrid(grid, pts);
            Finder F(grid, o, runPast); F.start = { a.x, a.z, a.th }; F.goal = end; F.ds = std::clamp(o.rMin * 0.6f, 20.0f, 32.0f);
            F.Smooth(run, must);
        }
        std::vector<Piece> pl; Pieces(run, pl, o); MergeTurns(pl, o);
        if (!std::isnan(w.level)) pl.back().by = w.level;
        // (a station or switch approach starts exactly where planned)
        if (!std::isnan(w.level) || !std::isnan(w.dir)) { pl.back().bx = w.x; pl.back().bz = w.z; }
        for (auto& pc : pl) { r.pieces.push_back(pc); r.skip.push_back(0); }
        run.clear(); must.clear();
    };
    for (size_t k = 1; k < S.size(); ++k) {
        const Stop& w = S[k];
        if (w.kind != 0) {                                  // a straight piece given by the plan
            flush();
            const float th = atan2f(w.z - from.z, w.x - from.x), h1 = std::isnan(w.level) ? onGround(w.x, w.z) : w.level;
            Piece pc{ from.x, from.z, w.x, w.z, th, th, h0, h1, false, false, false };
            pc.level = w.level;
            r.pieces.push_back(pc); r.skip.push_back(w.kind == 2);
            from = { w.x, w.z, std::isnan(w.dir) ? th : w.dir }; h0 = h1; continue;   // (a switch: the bent piece's end, not its chord)
        }
        const bool ahead = lookAhead && std::isnan(w.dir) && std::isnan(w.level) && k + 1 < S.size() && S[k + 1].kind == 0;
        std::vector<Move> part; bool ok = false, via = false; Opt leg = o;
        // steps 3..5 climb in grade (x1.35, x1.8, x2.4, never over 14 %) before the earthworks go deep: one try straight to a
        // 26 % line was all a descent of 200 m in 900 m got (user 2026-12-13); at 8 % it needed no tunnel at all
        // then, for a railway (its radius is large), the radius eases to 0.8 and 0.62 of the wanted one - not below rMinFloor - before the earthworks go deep
        static const int kRelax[12] = { 0, 1, 2, 3, 3, 3, 3, 3, 3, 3, 4, 5 }; static const float kGrade[12] = { 1, 1, 1, 1.35f, 1.8f, 2.4f, 3.2f, 4.2f, 4.2f, 4.2f, 1, 1 };
        static const float kRad[12] = { 1, 1, 1, 1, 1, 1, 1, 1, 0.8f, 0.62f, 0.62f, 0.62f };
        for (int step = 0; step < 12 && !ok; ++step) {
            if (kRad[step] < 1 && o.rMinFloor <= 0 && kRelax[step] < 4) continue;   // (the radius steps are the railway's; the deep steps 10, 11 are every net's - skipped for roads since v0.209.0, 2026-12-15)
            const int relax = kRelax[step];
            if (relax == 1 && !ahead) continue;             // (1: without looking ahead)
            if (relax == 2) { leg.maxCut *= 1.6f; leg.maxFill = o.fillCap; }
            if (relax == 3) leg.gMax = std::max(o.gMax, std::min(o.gMax * kGrade[step], 0.14f));
            if (o.rMinFloor > 0) leg.rMin = std::max(std::min(o.rMinFloor, o.rMin), o.rMin * kRad[step]);
            // last: cuts as deep as it takes (tunnels where they can be) - the bank stays low: bridges, or down and up
            if (relax >= 4) { leg.deep = true; leg.maxCut = 1000; leg.maxFill = o.fillCap; leg.wCut = std::min(leg.wCut, 0.02f); leg.greed = std::max(leg.greed, 2.5f); }
            if (relax == 5) { leg.cross = true; leg.maxFill = std::max(leg.maxFill, 3 * o.fillCap); }   // (last: a bank the viaducts after the profile may still replace, else the route is refused)
            float hFree = w.level;
            if (leg.deep && std::isnan(w.level)) {      // a point too high to climb to is passed below; the last resort is a steeper line
                const float d = std::max(50.0f, hypotf(w.x - from.x, w.z - from.z)), end = onGround(w.x, w.z);
                if (k + 1 < S.size()) hFree = std::clamp(end, h0 - o.gMax * d, h0 + o.gMax * d);
                else if (relax == 5) leg.gMax = std::max(leg.gMax, 1.1f * fabsf(end - h0) / d);
            }
            via = ahead && relax == 0;
            leg.maxNodes = via ? 150000 : relax < 2 ? std::min(o.maxNodes, 350000) : relax < 4 ? std::min(o.maxNodes, 120000) : relax == 4 ? std::min(o.maxNodes, 500000) : std::min(o.maxNodes, 900000);   // (a hopeless try must not cost many seconds)
            const Pose to = via ? Pose{ S[k + 1].x, S[k + 1].z, S[k + 1].dir } : Pose{ w.x, w.z, w.dir };
            const float hTo = via ? S[k + 1].level : w.level;
            Grid grid; std::vector<Pose> pts{ from, to }; if (via) pts.push_back({ w.x, w.z, NAN }); makeGrid(grid, pts);
            Finder F(grid, leg, past); F.start = from; F.hStart = h0; F.goal = to; F.hGoal = leg.deep ? hFree : hTo;
            if (via) { F.useVia = true; F.via = { w.x, w.z, NAN }; }
            part.clear(); ok = F.Run(part); r.expanded += F.expanded;
            // a leg that winds round a short chord (user 2026-12-15: a point 83 m from a switch, inside the turning circle - a loop of 767 m; two points 340 m apart - a ring
            // of 860 m round the start): searched again with the first analytic way to the goal no longer taken as it came (strictFin), then, for a railway, with the radius
            // eased to 0.8 and 0.62 of the wanted one (not under rMinFloor); the shorter way is taken
            if (ok && !via && !leg.cross && !part.empty()) {
                float len = 0; for (auto& m : part) len += m.len;
                const float chord = hypotf(to.x - from.x, to.z - from.z);
                bool tangled = SelfOverlap(part, leg.sep);
                if (tangled && dbg) dbg("route leg %d: the way comes back to itself (%.0f m for a chord of %.0f m)", (int)k, len, chord);
                auto absurd = [&](float l, float rr, bool tg) { return tg || (chord < 6 * rr && l > 1.3f * chord + 0.5f * rr); };
                if (absurd(len, leg.rMin, tangled)) {
                    struct Try { float rMin; bool strict; };
                    std::vector<Try> tries{ { leg.rMin, true } };
                    if (o.rMinFloor > 0) for (float f : { 0.8f, 0.62f }) { const float rr = std::max(o.rMinFloor, o.rMin * f); if (rr < leg.rMin - 1) tries.push_back({ rr, true }); }
                    for (auto& t : tries) {
                        Opt e = leg; e.rMin = t.rMin;
                        Grid g2; makeGrid(g2, pts); Finder F2(g2, e, past); F2.start = from; F2.hStart = h0; F2.goal = to; F2.hGoal = F.hGoal; F2.ds = std::clamp(e.rMin * 0.6f, 20.0f, 32.0f); F2.strictFin = t.strict;
                        std::vector<Move> p2; const bool ok2 = F2.Run(p2); r.expanded += F2.expanded; float len2 = 0; for (auto& m : p2) len2 += m.len;
                        const bool tg2 = ok2 && SelfOverlap(p2, e.sep);
                        if (dbg) dbg("route leg %d: a way of %.0f m for a chord of %.0f m, radius %.0f m -> %s %.0f m with radius %.0f m", (int)k, len, chord, leg.rMin, ok2 ? "way of" : "nothing,", len2, e.rMin);
                        if (ok2 && (len2 < 0.8f * len || (tangled && !tg2 && len2 < len))) { part = p2; leg = e; len = len2; tangled = tg2; if (!absurd(len, leg.rMin, tangled)) break; }
                    }
                }
            }
            if (dbg && step == 0) dbg("route leg %d from %.0f %.0f heading %.0f h %.1f (ground %.1f) to %.0f %.0f heading %.0f level %.1f (ground %.1f)", (int)k, from.x, from.z, from.th * 57.3f, h0, onGround(from.x, from.z), w.x, w.z, w.dir * 57.3f, w.level, onGround(w.x, w.z));
            if (dbg) dbg("route leg %d step %d (relax %d): grade %.1f %%, cut %.0f, deep %d, %s, %d nodes; refused: house %d line %d water %d steep %d earthworks %d bridge %d own way %d", (int)k, step, relax, leg.gMax * 100, leg.maxCut, (int)leg.deep, ok ? "found" : "nothing", F.expanded, F.why[1], F.why[2], F.why[3], F.why[4], F.why[5], F.why[6], F.why[7]);
            if (dbg && ok) { int bad = 0; for (auto& m : part) { const float f0 = m.h0 - ground(m.x, m.z); float x = m.x, z = m.z, th = m.th; Advance(x, z, th, m.k, m.len); const float f1 = m.h1 - ground(x, z);
                    if ((f0 > o.fillCap + 3 || f1 > o.fillCap + 3) && bad++ < 4) dbg("  search move type %d k %.4f len %.0f from %.0f %.0f h %.1f (bank %.1f) to %.0f %.0f h %.1f (bank %.1f)", (int)m.type, m.k, m.len, m.x, m.z, m.h0, f0, x, z, m.h1, f1); } }
            if (o.stop && *o.stop) return false;
            if (ok && relax >= 2) r.eased = std::max(r.eased, relax);
            if (ok) { r.gMax = std::max(r.gMax, leg.gMax); r.cut = std::max(r.cut, leg.maxCut); r.rUsed = std::min(r.rUsed, leg.rMin); }
        }
        if ((!ok || part.empty()) && !(o.stop && *o.stop)) {
            // the leg led straight (user 2026-12-13: "the railway will not build"): the ground ignored, only houses, turns
            // and water; an even climb to the point - viaducts and tunnels then keep the earthworks low
            Grid grid; const std::vector<Pose> pts{ from, { w.x, w.z, w.dir } }; makeGrid(grid, pts);
            for (auto& v : grid.h) v = v < o.waterY ? o.waterY - 2 : o.waterY + 1;
            Opt d = o; d.deep = true; d.cross = true; d.tunnels = false; d.bridges = true; d.maxCut = d.maxFill = 1000; d.greed = 2.5f;
            for (auto& v : grid.dir) v = 0;     // (crossing anything at any angle)
            const Past none; Finder F(grid, d, none); F.start = from; F.hStart = o.waterY + 1; F.goal = { w.x, w.z, w.dir }; F.hGoal = NAN;
            via = false; part.clear(); ok = F.Run(part); r.expanded += F.expanded;
            if (ok && !part.empty()) {
                const float end = std::isnan(w.level) ? onGround(w.x, w.z) : w.level; float len = 0, at = 0; for (auto& m : part) len += m.len;
                for (auto& m : part) { m.h0 = h0 + (end - h0) * at / std::max(1.0f, len); at += m.len; m.h1 = h0 + (end - h0) * at / std::max(1.0f, len); }
                ++r.direct; r.cut = std::max(r.cut, d.maxCut); r.gMax = std::max(r.gMax, fabsf(end - h0) / std::max(1.0f, len) * 1.05f);
            }
        }
        if (!ok || part.empty()) { r.failed = (int)k; return false; }
        if (via) { size_t n = 0; while (n < part.size() && !part[n].via) ++n;                  // only up to the point
            while (n + 1 < part.size() && part[n].type == 1 && part[n + 1].type == 1) ++n;      // (a bridge is kept whole)
            if (n < part.size()) part.resize(n + 1); }
        if (run.empty()) runPast = past;
        for (auto& m : part) { const int n = (int)(m.len / 8) + 1; for (int q = 0; q <= n; ++q) { float x = m.x, z = m.z, th = m.th; Advance(x, z, th, m.k, m.len * q / n); past.add({ x, z, m.h0 + (m.h1 - m.h0) * q / n, past.total + m.len * q / n }); } past.total += m.len; }
        const Move& last = part.back(); float x = last.x, z = last.z, th = last.th; Advance(x, z, th, last.k, last.len);
        from = { x, z, th }; h0 = last.h1;
        run.insert(run.end(), part.begin(), part.end()); runStop = k;
        // a waypoint inside the run stays passed; a station or switch approach ends the run exactly where planned
        if (!std::isnan(w.level) || !std::isnan(w.dir)) { flush(); from.x = w.x; from.z = w.z; }
        else if (k + 1 < S.size()) must.push_back({ w.x, w.z, NAN });
    }
    flush();
    for (size_t k = 1; k + 1 < S.size() && !r.pieces.empty(); ++k) if (S[k].kind == 0 && std::isnan(S[k].level)) {
        size_t best = 0; float bd = 1e9f;
        for (size_t i = 0; i < r.pieces.size(); ++i) { const float d = hypotf(r.pieces[i].bx - S[k].x, r.pieces[i].bz - S[k].z); if (d < bd) { bd = d; best = i; } }
        r.pieces[best].pin = true;
    }
    return true;
}
// looking ahead first; where that corners the route so far that it must cross itself (or finds nothing), leg by leg
template <class MakeGrid, class Ground>
bool Route(const std::vector<Stop>& S, const Opt& o, MakeGrid makeGrid, Ground ground, Result& r) {
    const bool ok = RouteOnce(S, o, makeGrid, ground, r, true);
    if (ok && r.eased < 5) return true;
    Result p; if (!RouteOnce(S, o, makeGrid, ground, p, false) || (ok && p.eased >= r.eased)) { if (!ok && !r.failed) r.failed = p.failed; return ok; }
    p.expanded += r.expanded; r = p; return true;
}
}

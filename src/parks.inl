// ===== Park generator (included into ui.cpp inside its anonymous namespace) =====
// A separate tool under the planner's toggle button: the player outlines a zone the same way as a district; the zone
// is trimmed to the free ground (outside the district frame, off existing buildings, roads and footpaths), then
// filled with a grid of footpaths, a fountain in the middle (only with a water substation in reach: fountains fill
// from it), monuments in the blocks, and every outer path end is led to the nearest street or footpath.

struct ParkItem { int type; float u, v, w, d; int rot; float ou, ov; };
struct Park {
    bool ok = false;
    Area a;                                     // zone as drawn (frame along its longest edge)
    float u0 = 0, v0 = 0; int W = 0, H = 0;     // 5 m mask over the zone
    std::vector<char> m;                        // 1 = free park ground
    int cells = 0, cutCells = 0;
    std::vector<PathSeg> paths, links;          // own grid, links to the outside
    std::vector<ParkItem> items;
    std::vector<std::pair<V2, int>> trees;      // position, index into kParkTrees
    bool water = false;
    std::vector<std::vector<V3>> edge;          // overlay: outline of the trimmed ground
} g_park;
bool  g_parkOpen = false, g_parkDirty = false, g_parkClip = true, g_parkFount = true, g_parkStatues = true;
float g_parkStep = 36;
int   g_parkStyle = 1;                      // 0 regular grid, 1 landscape (ring walk, curved paths, square, alleys, groves)
bool  g_parkTrees = true; float g_parkTreeStep = 9;
int   g_parkJobsT = 0;
// park trees (forest type names of the game, see eng::TreeTypes): leafy trees, poplars, pines, bushes
const char* kParkTrees[] = { "strom", "strom", "topol", "pine2", "pine3", "kriak", "kriak2" };
int   g_parkPathKind = 1;                       // 0 trail, 1 gravel, 2 asphalt
int   g_parkRun = 0;                            // 1 = jobs queued
int   g_parkJobsB = 0, g_parkJobsP = 0;
std::string g_parkNote;
const float kPC = 5.0f;                         // mask cell
V2 ParkTurn(int rot, float x, float z) {     // the same quarter turns as the planner (model X along +u at rot 0)
    switch (rot & 3) { case 0: return { x, z }; case 1: return { -z, x }; case 2: return { -x, -z }; default: return { z, -x }; }
}

int ParkType(const char* id) {
    const auto& all = catalog::All();
    for (size_t i = 0; i < all.size(); ++i) if (all[i].id == id) return (int)i;
    return -1;
}
bool ParkFree(float u, float v) {
    int i = (int)floorf((u - g_park.u0) / kPC), j = (int)floorf((v - g_park.v0) / kPC);
    return i >= 0 && j >= 0 && i < g_park.W && j < g_park.H && g_park.m[(size_t)j * g_park.W + i];
}
float SegDist(const PathSeg& s, float u, float v, float* pu = nullptr, float* pv = nullptr) {
    float du = s.u2 - s.u1, dv = s.v2 - s.v1, l2 = du * du + dv * dv;
    float t = l2 > 0 ? std::clamp(((u - s.u1) * du + (v - s.v1) * dv) / l2, 0.0f, 1.0f) : 0;
    float qu = s.u1 + du * t, qv = s.v1 + dv * t;
    if (pu) { *pu = qu; *pv = qv; }
    return hypotf(qu - u, qv - v);
}

void GenPark() {
    Park& p = g_park;
    Area& a = p.a;
    p.paths.clear(); p.links.clear(); p.items.clear(); p.edge.clear(); p.trees.clear();
    // existing lines in the park frame: roads (kept 7 m away) and footpaths (4 m)
    std::vector<PathSeg> roads, foot;
    {   std::vector<std::vector<V3>> L;
        eng::ListNetLines(0xf7a0, L);
        for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) { V2 x = WorldToLocal(a, l[k]), y = WorldToLocal(a, l[k + 1]); roads.push_back({ x.u, x.v, y.u, y.v }); }
        for (int mo : { 0xf968, 0xf7a8, 0xf908, 0xf8b0 }) {
            eng::ListNetLines(mo, L);
            for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) { V2 x = WorldToLocal(a, l[k]), y = WorldToLocal(a, l[k + 1]); foot.push_back({ x.u, x.v, y.u, y.v }); }
        }
    }
    // the district plan (built or not): its streets and footpaths count as lines too
    std::vector<PathSeg> planRoads, planFoot;
    if (g_area.ok) {
        auto conv = [&](float u1, float v1, float u2, float v2) {
            V2 x = WorldToLocal(a, LocalToWorld(g_area, u1, v1, 0)), y = WorldToLocal(a, LocalToWorld(g_area, u2, v2, 0));
            return PathSeg{ x.u, x.v, y.u, y.v };
        };
        for (auto& r : g_plan.roads) planRoads.push_back(conv(r.u1, r.v1, r.u2, r.v2));
        for (auto& r : g_plan.paths) planFoot.push_back(conv(r.u1, r.v1, r.u2, r.v2));
    }
    auto nearSet = [](const std::vector<PathSeg>& set, float u, float v, float r) {
        for (auto& s : set) {
            if (u < std::min(s.u1, s.u2) - r || u > std::max(s.u1, s.u2) + r || v < std::min(s.v1, s.v2) - r || v > std::max(s.v1, s.v2) + r) continue;
            if (SegDist(s, u, v) < r) return true;
        }
        return false;
    };
    p.u0 = a.minU; p.v0 = a.minV;
    p.W = (int)ceilf((a.maxU - a.minU) / kPC); p.H = (int)ceilf((a.maxV - a.minV) / kPC);
    p.m.assign((size_t)p.W * p.H, 0);
    int inside = 0;
    for (int j = 0; j < p.H; ++j) for (int i = 0; i < p.W; ++i) {
        float u = p.u0 + (i + 0.5f) * kPC, v = p.v0 + (j + 0.5f) * kPC;
        if (!PolyContains(a.local, u, v)) continue;
        ++inside;
        V3 w = LocalToWorld(a, u, v, 0);
        if (eng::Occupied(w.x, w.z)) continue;
        if (g_parkClip && g_area.ok) {      // trimmed to the district frame: the park keeps outside it
            V2 l = WorldToLocal(g_area, w);
            if (PolyContains(g_area.local, l.u, l.v)) continue;
        }
        if (nearSet(roads, u, v, 7) || nearSet(planRoads, u, v, 7) || nearSet(foot, u, v, 4) || nearSet(planFoot, u, v, 4)) continue;
        p.m[(size_t)j * p.W + i] = 1;
    }
    {   // keep the biggest connected patch
        std::vector<int> lab(p.m.size(), 0); int best = 0, bestN = 0, cur = 0;
        for (size_t s = 0; s < p.m.size(); ++s) {
            if (!p.m[s] || lab[s]) continue;
            ++cur; int n = 0; std::vector<size_t> st{ s }; lab[s] = cur;
            while (!st.empty()) {
                size_t c = st.back(); st.pop_back(); ++n;
                int ci = (int)(c % p.W), cj = (int)(c / p.W);
                const int di[4] = { 1, -1, 0, 0 }, dj[4] = { 0, 0, 1, -1 };
                for (int k = 0; k < 4; ++k) {
                    int ni = ci + di[k], nj = cj + dj[k];
                    if (ni < 0 || nj < 0 || ni >= p.W || nj >= p.H) continue;
                    size_t q = (size_t)nj * p.W + ni;
                    if (p.m[q] && !lab[q]) { lab[q] = cur; st.push_back(q); }
                }
            }
            if (n > bestN) { bestN = n; best = cur; }
        }
        for (size_t s = 0; s < p.m.size(); ++s) p.m[s] = p.m[s] && lab[s] == best;
        p.cells = bestN; p.cutCells = inside - bestN;
    }
    if (p.cells < 16) { g_parkNote = T("Свободной земли в зоне почти нет."); return; }
    // outline of the trimmed ground for the overlay: cell edges between free and not free
    for (int j = 0; j <= p.H; ++j) for (int i = 0; i <= p.W; ++i) {
        auto at = [&](int x, int y) { return x >= 0 && y >= 0 && x < p.W && y < p.H && p.m[(size_t)y * p.W + x]; };
        float u = p.u0 + i * kPC, v = p.v0 + j * kPC;
        if (at(i, j) != at(i, j - 1) && i < p.W) p.edge.push_back({ LocalToWorld(a, u, v), LocalToWorld(a, u + kPC, v) });
        if (at(i, j) != at(i - 1, j) && j < p.H) p.edge.push_back({ LocalToWorld(a, u, v), LocalToWorld(a, u, v + kPC) });
    }
    // centre of the free ground
    float cu = 0, cv = 0;
    for (int j = 0; j < p.H; ++j) for (int i = 0; i < p.W; ++i) if (p.m[(size_t)j * p.W + i]) { cu += p.u0 + (i + 0.5f) * kPC; cv += p.v0 + (j + 0.5f) * kPC; }
    cu /= p.cells; cv /= p.cells;
    const float st = g_parkStep;
    std::vector<float> gu, gv;
    std::vector<V2> ring;                       // landscape: the ring walk (closed polyline)
    float plazaR = 0;                           // landscape: radius of the round square in the middle
    if (g_parkStyle == 0) {
    // grid of footpaths: lines every step through the centre, cut to runs over free ground (margin: the cells on both
    // sides of the line must be free too, so a path never grazes a wall)
    auto run = [&](bool alongU, float c, float lo, float hi) {
        float t0 = -1;
        for (float t = lo; t <= hi + 0.01f; t += 1.0f) {
            float u = alongU ? t : c, v = alongU ? c : t;
            bool ok = ParkFree(u, v) && (alongU ? ParkFree(u, v - 3) && ParkFree(u, v + 3) : ParkFree(u - 3, v) && ParkFree(u + 3, v));
            if (ok && t0 < 0) t0 = t;
            if ((!ok || t > hi) && t0 >= 0) {
                float t1 = t - 1.0f;
                if (t1 - t0 >= 10) p.paths.push_back(alongU ? PathSeg{ t0, c, t1, c } : PathSeg{ c, t0, c, t1 });
                t0 = -1;
            }
        }
        if (t0 >= 0 && hi - t0 >= 10) p.paths.push_back(alongU ? PathSeg{ t0, c, hi, c } : PathSeg{ c, t0, c, hi });
    };
    for (float u = cu - st * floorf((cu - a.minU) / st); u <= a.maxU; u += st) gu.push_back(u);
    for (float v = cv - st * floorf((cv - a.minV) / st); v <= a.maxV; v += st) gv.push_back(v);
    // the middle block is kept open for the fountain / monument: lines at cu +- st/2 instead of cu (the grid is
    // shifted by half a step so the centre falls inside a block)
    for (auto& u : gu) u += st / 2;
    for (auto& v : gv) v += st / 2;
    for (float v : gv) run(true, v, a.minU, a.maxU);
    for (float u : gu) run(false, u, a.minV, a.maxV);
    } else {
        // Landscape park (user, 2026-11-28: "prettier and livelier, not just straight paths"): a ring walk that follows
        // the shape of the free ground (an ellipse from its spread, with a slight wave), curved paths from the ring to a
        // round square in the middle, the square's monument / fountain in the centre. Pieces are 6..9 m long - the
        // game takes footpaths from ~5 m.
        double suu = 0, svv = 0, suv = 0;
        for (int j = 0; j < p.H; ++j) for (int i = 0; i < p.W; ++i) if (p.m[(size_t)j * p.W + i]) {
            float du = p.u0 + (i + 0.5f) * kPC - cu, dv = p.v0 + (j + 0.5f) * kPC - cv; suu += du * du; svv += dv * dv; suv += du * dv; }
        suu /= p.cells; svv /= p.cells; suv /= p.cells;
        float th = 0.5f * atan2f((float)(2 * suv), (float)(suu - svv));
        float l1 = (float)((suu + svv) / 2 + sqrt((suu - svv) * (suu - svv) / 4 + suv * suv)), l2 = (float)((suu + svv) / 2 - sqrt((suu - svv) * (suu - svv) / 4 + suv * suv));
        float ra = 1.73f * sqrtf(std::max(l1, 1.0f)), rb = 1.73f * sqrtf(std::max(l2, 1.0f));
        auto ellipse = [&](float k, float ph, int n) {
            std::vector<V2> pts;
            for (int i = 0; i < n; ++i) {
                float t = 6.2831853f * i / n, w = 1 + 0.07f * sinf(3 * t + ph);
                float x = cosf(t) * ra * k * w, y = sinf(t) * rb * k * w;
                pts.push_back({ cu + x * cosf(th) - y * sinf(th), cv + x * sinf(th) + y * cosf(th) });
            }
            return pts;
        };
        for (float k = 0.8f; k > 0.25f && ring.empty(); k -= 0.05f) {
            float per = 6.2831853f * sqrtf((ra * ra + rb * rb) / 2) * k;
            int n = std::max(12, (int)(per / 8));
            auto pts = ellipse(k, 1.3f, n);
            bool ok = true;
            for (auto& q : pts) if (!ParkFree(q.u, q.v) || !ParkFree(q.u + 3, q.v) || !ParkFree(q.u - 3, q.v) || !ParkFree(q.u, q.v + 3) || !ParkFree(q.u, q.v - 3)) { ok = false; break; }
            if (ok) ring = pts;
        }
        if (!ring.empty()) for (size_t i = 0; i < ring.size(); ++i) { const V2 &x = ring[i], &y = ring[(i + 1) % ring.size()]; p.paths.push_back({ x.u, x.v, y.u, y.v }); }
        // the square in the middle: a 12-sided ring round the centre decoration
        int centreType = -1;
        for (auto id : { "fountain1", "fountain2", "monument_statue_big", "monument_star", "monument_statue_small" }) {
            int t = ParkType(id); if (t < 0) continue;
            if (std::string(id).rfind("fountain", 0) == 0 && !(g_parkFount && p.water)) continue;
            if (std::string(id).rfind("monument", 0) == 0 && !g_parkStatues) continue;
            centreType = t; break;
        }
        plazaR = 10;
        if (centreType >= 0) { const auto& ct = catalog::All()[centreType]; plazaR = std::max(10.0f, hypotf(ct.sx, ct.sz) / 2 + 5); }
        std::vector<V2> plaza;
        for (int i = 0; i < 12; ++i) { float t = 6.2831853f * i / 12; plaza.push_back({ cu + cosf(t) * plazaR, cv + sinf(t) * plazaR }); }
        bool plazaOk = !ring.empty();
        for (auto& q : plaza) if (!ParkFree(q.u, q.v)) plazaOk = false;
        if (plazaOk) {
            for (int i = 0; i < 12; ++i) { const V2 &x = plaza[i], &y = plaza[(i + 1) % 12]; p.paths.push_back({ x.u, x.v, y.u, y.v }); }
            // curved paths: from every third plaza corner to the ring vertex a quarter turn on, a gentle S (quadratic
            // Bezier with its control point pushed sideways), sampled every ~8 m
            for (int k = 0; k < 4; ++k) {
                const V2& A = plaza[k * 3];
                float ang = atan2f(A.v - cv, A.u - cu) + 0.45f;
                size_t bi = 0; float bd = 1e9f;
                for (size_t i = 0; i < ring.size(); ++i) { float d = fabsf(remainderf(atan2f(ring[i].v - cv, ring[i].u - cu) - ang, 6.2831853f)); if (d < bd) { bd = d; bi = i; } }
                const V2& B = ring[bi];
                float L = hypotf(B.u - A.u, B.v - A.v);
                if (L < 16) continue;
                V2 C{ (A.u + B.u) / 2 - (B.v - A.v) * 0.22f, (A.v + B.v) / 2 + (B.u - A.u) * 0.22f };
                int n = std::max(2, (int)(L / 8));
                std::vector<V2> cur;
                for (int i = 0; i <= n; ++i) { float t = (float)i / n, a0 = (1 - t) * (1 - t), a1 = 2 * (1 - t) * t, a2 = t * t;
                    cur.push_back({ a0 * A.u + a1 * C.u + a2 * B.u, a0 * A.v + a1 * C.v + a2 * B.v }); }
                bool ok = true; for (auto& q : cur) if (!ParkFree(q.u, q.v)) ok = false;
                if (!ok) continue;
                for (size_t i = 0; i + 1 < cur.size(); ++i) p.paths.push_back({ cur[i].u, cur[i].v, cur[i + 1].u, cur[i + 1].v });
            }
        }
        Log("park (landscape): ring %d pieces (%.0f x %.0f m, %.0f deg), square r %.0f m %s", (int)ring.size(), ra * 2, rb * 2, th * 57.3f, plazaR, plazaOk ? "" : "(no room)");
        if (ring.empty()) {      // the ground is too narrow for a ring: fall back to the grid
            g_parkStyle = 0; GenPark(); g_parkStyle = 1; return;
        }
    }
    // decorations: one per block centre where it fits, the biggest in the block nearest the centre
    p.water = false;
    {   std::vector<eng::WorldBld> world; eng::ListBuildings(world);
        V3 cw = LocalToWorld(a, cu, cv, 0);
        for (auto& w : world) if (w.id == "water_substation" && hypotf(w.pos.x - cw.x, w.pos.z - cw.z) < 240) p.water = true;
        if (g_area.ok) for (auto& n : g_plan.utilNodes[0]) { V3 x = LocalToWorld(g_area, n.u, n.v, 0); if (hypotf(x.x - cw.x, x.z - cw.z) < 240) p.water = true; }
    }
    const auto& all = catalog::All();
    std::vector<int> centre, small;
    if (g_parkFount && p.water) for (auto id : { "fountain1", "fountain2", "fountain3" }) centre.push_back(ParkType(id));
    if (g_parkStatues) for (auto id : { "monument_statue_big", "monument_star", "monument_statue_small" }) centre.push_back(ParkType(id));
    if (g_parkFount && p.water) small.push_back(ParkType("fountain3"));
    if (g_parkStatues) for (auto id : { "monument_statue_small", "monument_molotok1", "monument_emblem", "monument_star" }) small.push_back(ParkType(id));
    centre.erase(std::remove(centre.begin(), centre.end(), -1), centre.end());
    small.erase(std::remove(small.begin(), small.end(), -1), small.end());
    auto fits = [&](float bu, float bv, float w, float d) {
        for (float x = -w / 2 - 2; x <= w / 2 + 2.01f; x += 2.5f) for (float y = -d / 2 - 2; y <= d / 2 + 2.01f; y += 2.5f)
            if (!ParkFree(bu + x, bv + y)) return false;
        for (auto& s : p.paths)            // 3 m clear of every path (any direction): the paths' points against the box
            for (int q = 0; q <= 8; ++q) {
                float pu = s.u1 + (s.u2 - s.u1) * q / 8, pv = s.v1 + (s.v2 - s.v1) * q / 8;
                if (fabsf(pu - bu) < w / 2 + 3 && fabsf(pv - bv) < d / 2 + 3) return false;
            }
        return true;
    };
    auto place = [&](float bu, float bv, const std::vector<int>& list, int start) {
        for (size_t k = 0; k < list.size(); ++k) {
            int t = list[(start + k) % list.size()];
            for (int rot = 0; rot < 2; ++rot) {
                float w = rot ? all[t].sz : all[t].sx, d = rot ? all[t].sx : all[t].sz;
                if (!fits(bu, bv, w, d)) continue;
                V2 off = ParkTurn(rot, all[t].cx, all[t].cz);
                p.items.push_back({ t, bu, bv, w, d, rot, bu - off.u, bv - off.v });
                return true;
            }
        }
        return false;
    };
    if (g_parkStyle != 0) {
        if (!centre.empty() && plazaR > 0) place(cu, cv, centre, 0);
        // along the ring, on its inner side every ~70 m
        float acc = 0; int smallNo2 = 0;
        for (size_t i = 0; i < ring.size() && !small.empty(); ++i) {
            const V2 &x = ring[i], &y = ring[(i + 1) % ring.size()];
            acc += hypotf(y.u - x.u, y.v - x.v);
            if (acc < 70) continue;
            acc = 0;
            float du = cu - x.u, dv = cv - x.v, dl = std::max(1.0f, hypotf(du, dv));
            if (place(x.u + du / dl * 10, x.v + dv / dl * 10, small, smallNo2)) ++smallNo2;
        }
    }
    // block centres sorted by distance from the middle
    std::vector<std::pair<float, V2>> blocks;
    if (g_parkStyle == 0)
    for (size_t i = 0; i <= gu.size(); ++i) for (size_t j = 0; j <= gv.size(); ++j) {
        float bu = gu[0] - st / 2 + i * st, bv = gv[0] - st / 2 + j * st;
        if (ParkFree(bu, bv)) blocks.push_back({ hypotf(bu - cu, bv - cv), { bu, bv } });
    }
    std::sort(blocks.begin(), blocks.end(), [](auto& x, auto& y) { return x.first < y.first; });
    int smallNo = 0;
    for (size_t k = 0; k < blocks.size() && g_parkStyle == 0; ++k) {
        const V2& b = blocks[k].second;
        if (k == 0) { if (!centre.empty()) place(b.u, b.v, centre, 0); continue; }
        if (small.empty()) break;
        int bi = (int)floorf((b.u - cu) / st + 100), bj = (int)floorf((b.v - cv) / st + 100);
        if ((bi + bj) & 1) continue;      // every other block keeps only grass and trees
        if (place(b.u, b.v, small, smallNo)) ++smallNo;
    }
    // each decoration joined to the nearest path from its nearest footpath connection
    for (auto& it : p.items) {
        float bestL = 1e9f; PathSeg best{};
        for (auto& c : all[it.type].conns) {
            if (c.kind != 0) continue;
            V2 o = ParkTurn(it.rot, c.x, c.z);
            float su = it.ou + o.u, sv = it.ov + o.v;
            for (auto& s : p.paths) {
                float qu, qv, d = SegDist(s, su, sv, &qu, &qv);
                if (d < bestL) { bestL = d; best = { su, sv, qu, qv }; }
            }
        }
        if (bestL >= 5 && bestL < 40) p.links.push_back(best);
    }
    // outer ends of the grid led to the nearest street (crossing it: the game joins a footpath to a finished road
    // only by a crossing) or footpath, up to 35 m away
    std::vector<V2> ends;
    if (g_parkStyle == 0) for (auto& s : p.paths) { ends.push_back({ s.u1, s.v1 }); ends.push_back({ s.u2, s.v2 }); }
    else {
        std::vector<std::pair<float, V2>> rv;
        for (auto& q : ring) {
            float d = 1e9f;
            for (auto* set : { &foot, &planFoot, &roads, &planRoads }) for (auto& sg : *set) d = std::min(d, SegDist(sg, q.u, q.v));
            if (d < 35) rv.push_back({ d, q });
        }
        std::sort(rv.begin(), rv.end(), [](auto& x, auto& y) { return x.first < y.first; });
        for (auto& c : rv) {
            bool farOk = true; for (auto& e : ends) if (hypotf(e.u - c.second.u, e.v - c.second.v) < 60) farOk = false;
            if (farOk && ends.size() < 4) ends.push_back(c.second);
        }
    }
    int linked = 0;
    for (auto& e : ends) {
        bool inner = false;          // an end lying on another park path is a junction, not an outer end
        for (auto& s : p.paths) if (g_parkStyle == 0 && (fabsf(s.u1 - e.u) > 0.1f || fabsf(s.v1 - e.v) > 0.1f) && (fabsf(s.u2 - e.u) > 0.1f || fabsf(s.v2 - e.v) > 0.1f) && SegDist(s, e.u, e.v) < 0.5f) inner = true;
        if (inner) continue;
        float bestD = 35; PathSeg best{}; bool found = false;
        auto look = [&](const std::vector<PathSeg>& set, bool road) {
            for (auto& s : set) {
                float qu, qv, d = SegDist(s, e.u, e.v, &qu, &qv);
                if (d >= bestD || d < 3) continue;
                float tu = qu, tv = qv;
                if (road) { tu += (qu - e.u) / d * 8; tv += (qv - e.v) / d * 8; }   // across the street
                bestD = d; best = { e.u, e.v, tu, tv }; found = true;
            }
        };
        look(foot, false); look(planFoot, false); look(roads, true); look(planRoads, true);
        if (found) { p.links.push_back(best); ++linked; }
    }
    // trees: a jittered grid over the free ground, 3 m clear of paths and links, 3 m clear of decorations
    if (g_parkTrees) {
        unsigned seed = 12345u;
        auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.0f; };
        const float ts = g_parkTreeStep;
        const int nT = (int)(sizeof(kParkTrees) / sizeof(kParkTrees[0]));
        auto addTree = [&](float tu, float tv, int type) {
            if (!ParkFree(tu, tv) || !ParkFree(tu + 2, tv) || !ParkFree(tu - 2, tv) || !ParkFree(tu, tv + 2) || !ParkFree(tu, tv - 2)) return;
            for (auto& s : p.paths) if (SegDist(s, tu, tv) < 3) return;
            for (auto& s : p.links) if (SegDist(s, tu, tv) < 3) return;
            for (auto& it : p.items) if (fabsf(tu - it.u) < it.w / 2 + 3 && fabsf(tv - it.v) < it.d / 2 + 3) return;
            for (auto& t : p.trees) if (hypotf(t.first.u - tu, t.first.v - tv) < 3.5f) return;
            p.trees.push_back({ { tu, tv }, type });
        };
        if (g_parkStyle == 0) {
            for (float v = a.minV + ts / 2; v < a.maxV; v += ts) for (float u = a.minU + ts / 2; u < a.maxU; u += ts)
                addTree(u + (rnd() - 0.5f) * ts * 0.6f, v + (rnd() - 0.5f) * ts * 0.6f, (int)(rnd() * nT) % nT);
        } else {
            // an alley of poplars on both sides of the ring walk, then groves of 3-6 mixed trees over the rest
            float acc = 0;
            for (size_t i = 0; i < ring.size(); ++i) {
                const V2 &x = ring[i], &y = ring[(i + 1) % ring.size()];
                float L = hypotf(y.u - x.u, y.v - x.v); if (L < 0.1f) continue;
                float nu = -(y.v - x.v) / L, nv = (y.u - x.u) / L;
                for (float t = 0; t < L; t += 1) { acc += 1; if (acc < ts) continue; acc = 0;
                    float pu = x.u + (y.u - x.u) * t / L, pv = x.v + (y.v - x.v) * t / L;
                    addTree(pu + nu * 4.5f, pv + nv * 4.5f, 2); addTree(pu - nu * 4.5f, pv - nv * 4.5f, 2); }
            }
            const float gs = ts * 2.6f;
            for (float v = a.minV + gs / 2; v < a.maxV; v += gs) for (float u = a.minU + gs / 2; u < a.maxU; u += gs) {
                float gu0 = u + (rnd() - 0.5f) * gs * 0.7f, gv0 = v + (rnd() - 0.5f) * gs * 0.7f;
                int n = 3 + (int)(rnd() * 4), type = (int)(rnd() * nT) % nT;
                for (int k = 0; k < n; ++k) { float an = rnd() * 6.2831853f, r = 2 + rnd() * 5;
                    addTree(gu0 + cosf(an) * r, gv0 + sinf(an) * r, rnd() < 0.7f ? type : (int)(rnd() * nT) % nT); }
            }
        }
    }
    char b[200];
    snprintf(b, sizeof(b), T("%.2f га свободно (обрезано %.2f га), дорожек %d, украшений %d, выходов к дорогам %d"),
             p.cells * kPC * kPC / 10000.0f, p.cutCells * kPC * kPC / 10000.0f, (int)p.paths.size(), (int)p.items.size(), linked);
    g_parkNote = b;
    if (!p.trees.empty()) { char tb[80]; snprintf(tb, sizeof(tb), T(", деревьев %d"), (int)p.trees.size()); g_parkNote += tb; }
    Log("park: %d cells (cut %d), paths %d, items %d, links %d, trees %d, water %d", p.cells, p.cutCells, (int)p.paths.size(), (int)p.items.size(), (int)p.links.size(), (int)p.trees.size(), (int)p.water);
}

void SetParkArea(const std::vector<V3>& pts) {
    Park& p = g_park;
    p = Park(); p.ok = true;
    Area& a = p.a; a.ok = true; a.pts = pts;
    size_t n = pts.size(), best = 0; float bl = -1;
    for (size_t i = 0; i < n; ++i) { const V3 &x = pts[i], &y = pts[(i + 1) % n]; float l = hypotf(y.x - x.x, y.z - x.z); if (l > bl) { bl = l; best = i; } }
    const V3 &x = pts[best], &y = pts[(best + 1) % n];
    a.ux = (y.x - x.x) / bl; a.uz = (y.z - x.z) / bl; a.vx = -a.uz; a.vz = a.ux; a.o = x;
    a.minU = a.minV = 1e9f; a.maxU = a.maxV = -1e9f;
    for (auto& q : pts) { V2 l = WorldToLocal(a, q); a.local.push_back(l); a.minU = std::min(a.minU, l.u); a.maxU = std::max(a.maxU, l.u); a.minV = std::min(a.minV, l.v); a.maxV = std::max(a.maxV, l.v); }
    GenPark();
}

void ParkBuild() {
    if (eng::InstantBusy() || !g_park.ok) return;
    Park& p = g_park; const auto& all = catalog::All();
    std::vector<eng::InstantJob> jobs;
    for (auto& it : p.items) {
        eng::InstantJob j; j.kind = 0; j.type = all[it.type].id;
        j.a = LocalToWorld(p.a, it.ou, it.ov, 0);
        j.rot = g_buildRotSign * (atan2f(p.a.uz, p.a.ux) + it.rot * kPi / 2);
        jobs.push_back(j);
    }
    g_parkJobsB = (int)jobs.size();
    std::vector<PathSeg> segs = p.paths; segs.insert(segs.end(), p.links.begin(), p.links.end());
    for (auto& s : Noded(segs)) {
        const PathSeg& q = s.first;
        if (hypotf(q.u2 - q.u1, q.v2 - q.v1) < 5) continue;      // the game refuses shorter footpaths
        eng::InstantJob j; j.kind = 2; j.lineType = g_parkPathKind - 1;
        j.a = LocalToWorld(p.a, q.u1, q.v1, 0); j.b = LocalToWorld(p.a, q.u2, q.v2, 0);
        jobs.push_back(j);
    }
    g_parkJobsP = (int)jobs.size() - g_parkJobsB;
    for (auto& t : p.trees) {           // trees last: the game plants saplings that grow over time
        eng::InstantJob j; j.kind = 6; j.type = kParkTrees[t.second]; j.a = LocalToWorld(p.a, t.first.u, t.first.v, 0);
        jobs.push_back(j);
    }
    g_parkJobsT = (int)p.trees.size();
    eng::QueueInstant(jobs);
    g_parkRun = 1;
    Log("park build: %d decorations, %d footpath pieces, %d trees queued", g_parkJobsB, g_parkJobsP, g_parkJobsT);
}

void ParkTick() {
    if (g_parkRun == 1 && !eng::InstantBusy()) {
        std::vector<int> c; eng::InstantResults(c);
        int b = 0, l = 0, tr = 0;
        for (size_t i = 0; i < c.size(); ++i) { if ((int)i < g_parkJobsB) b += c[i] == -1; else if ((int)i < g_parkJobsB + g_parkJobsP) l += c[i] == 1; else tr += c[i] == 1; }
        char t[200]; snprintf(t, sizeof(t), T("Построено: украшений %d/%d, дорожек %d/%d, деревьев %d/%d"), b, g_parkJobsB, l, g_parkJobsP, tr, g_parkJobsT);
        g_parkNote = t; g_parkRun = 0;
        Log("park summary: decorations %d/%d, footpaths %d/%d, trees %d/%d", b, g_parkJobsB, l, g_parkJobsP, tr, g_parkJobsT);
        diag::Count("park.trees_all_ok", tr == g_parkJobsT);
    }
    // test: DistrictPlanner.parktest = a 160 x 110 m park in the middle of the screen, generated and built
    static DWORD last = 0;
    if (GetTickCount() - last > 1000 && eng::Ready()) {
        last = GetTickCount();
        if (DeleteFileW((GameDir() + L"DistrictPlanner.treetest").c_str())) {   // test: list tree types, plant one row of each
            auto types = eng::TreeTypes(); std::string all;
            for (auto& t : types) all += " " + t;
            Log("tree types (%d):%s", (int)types.size(), all.c_str());
            V3 c; if (ViewCentre(c) && !eng::InstantBusy()) {
                std::vector<eng::InstantJob> jobs;
                for (size_t k = 0; k < types.size() && k < 12; ++k) for (int i = 0; i < 3; ++i) {
                    eng::InstantJob j; j.kind = 6; j.type = types[k]; j.a = { c.x - 60 + 10.0f * k, 0, c.z + 8.0f * i }; jobs.push_back(j);
                }
                eng::QueueInstant(jobs);
            }
        }
        if (DeleteFileW((GameDir() + L"DistrictPlanner.parktest").c_str())) {
            V3 c; if (ViewCentre(c)) {
                std::vector<V3> pts = { { c.x - 80, 0, c.z - 55 }, { c.x + 80, 0, c.z - 55 }, { c.x + 80, 0, c.z + 55 }, { c.x - 80, 0, c.z + 55 } };
                for (auto& q : pts) q.y = eng::TerrainHeight(q.x, q.z);
                SetParkArea(pts); g_parkOpen = true;
                ParkBuild();
            }
        }
    }
}

void DrawPark() {
    if (!g_park.ok) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    DrawPolyline(dl, [&] { auto o = g_park.a.pts; if (!o.empty()) o.push_back(o[0]); for (auto& q : o) q.y = eng::TerrainHeight(q.x, q.z) + 0.3f; return o; }(), IM_COL32(120, 220, 120, 200), 2.0f);
    for (auto& e : g_park.edge) DrawPolyline(dl, e, IM_COL32(40, 160, 60, 230), 2.0f);
    for (auto& s : g_park.paths) DrawPolyline(dl, Sample(g_park.a, s.u1, s.v1, s.u2, s.v2), IM_COL32(225, 200, 150, 240), 3.0f);
    for (auto& s : g_park.links) DrawPolyline(dl, Sample(g_park.a, s.u1, s.v1, s.u2, s.v2), IM_COL32(255, 170, 60, 240), 3.0f);
    const auto& all = catalog::All();
    for (auto& t : g_park.trees) { ImVec2 sp; if (Proj(LocalToWorld(g_park.a, t.first.u, t.first.v), sp)) dl->AddCircleFilled(sp, 3.5f, IM_COL32(30, 120, 40, 230)); }
    for (auto& it : g_park.items) {
        V3 c[4] = { LocalToWorld(g_park.a, it.u - it.w / 2, it.v - it.d / 2), LocalToWorld(g_park.a, it.u + it.w / 2, it.v - it.d / 2),
                    LocalToWorld(g_park.a, it.u + it.w / 2, it.v + it.d / 2), LocalToWorld(g_park.a, it.u - it.w / 2, it.v + it.d / 2) };
        ImVec2 s[4]; bool ok = true;
        for (int k = 0; k < 4; ++k) ok &= Proj(c[k], s[k]);
        if (!ok) continue;
        bool f = all[it.type].id.rfind("fountain", 0) == 0;
        dl->AddQuadFilled(s[0], s[1], s[2], s[3], f ? IM_COL32(70, 150, 230, 170) : IM_COL32(200, 200, 200, 170));
        dl->AddQuad(s[0], s[1], s[2], s[3], IM_COL32(30, 30, 30, 255), 1.5f);
    }
}

void ParkPanel() {
    ImGui::SetNextWindowSize(ImVec2(470, 400), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(760, 110), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("##dp_parks", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 wp = ImGui::GetWindowPos(); float ww = ImGui::GetWindowWidth(); const float hh = 36;
    dl->AddRectFilled(wp, ImVec2(wp.x + ww, wp.y + hh), IM_COL32(52, 110, 56, 255), ImGui::GetStyle().WindowRounding, ImDrawFlags_RoundCornersTop);
    const char* title = T(":: Парки ::"); ImVec2 ts = ImGui::CalcTextSize(title);
    dl->AddText(ImVec2(wp.x + (ww - ts.x) / 2, wp.y + (hh - ts.y) / 2), IM_COL32(255, 250, 230, 255), title);
    ImGui::SetCursorPos(ImVec2(ww - 32, 6));
    if (ImGui::InvisibleButton("##pclose", ImVec2(24, 24))) g_parkOpen = false;
    ImVec2 c(wp.x + ww - 20, wp.y + 18);
    dl->AddLine(ImVec2(c.x - 6, c.y - 6), ImVec2(c.x + 6, c.y + 6), IM_COL32(255, 240, 220, 230), 2.5f);
    dl->AddLine(ImVec2(c.x - 6, c.y + 6), ImVec2(c.x + 6, c.y - 6), IM_COL32(255, 240, 220, 230), 2.5f);
    ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().WindowPadding.x, hh + 8));

    ImGui::TextWrapped("%s", T("Отметьте зону парка. Если она задевает рамку района, здания или дороги — зона обрезается по свободной земле, дорожки выводятся к ближайшим улицам и тротуарам."));
    ImGui::BeginDisabled(!eng::Ready());
    const char* names[3] = { T("Прямоугольник"), T("Многоугольник"), T("Кисть") };
    for (int t = 0; t < 3; ++t) {
        if (t) ImGui::SameLine();
        bool active = g_pick && g_pickPark && g_drawTool == t;
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.43f, 0.22f, 1));
        if (ImGui::Button(active ? T("Отмена") : names[t], ImVec2(118, 0))) { g_pick = !active; g_pickPark = !active; g_drawTool = t; g_draft.clear(); g_brushCells.clear(); }
        if (active) ImGui::PopStyleColor();
    }
    if (g_drawTool == 2 && g_pickPark) {
        ImGui::SetNextItemWidth(160); ImGui::SliderFloat(T("радиус кисти, м"), &g_brushR, 10, 150, "%.0f");
        if (g_pick && !g_brushCells.empty()) { ImGui::SameLine(); if (ImGui::SmallButton(T("Готово"))) FinishBrush(); }
    }
    ImGui::EndDisabled();
    bool re = false;
    re |= ImGui::Checkbox(T("обрезать по рамке района"), &g_parkClip);
    {   const char* styles[] = { T("регулярный (сетка дорожек)"), T("ландшафтный (кольцевая аллея, изогнутые дорожки, площадь, рощи)") };
        ImGui::SetNextItemWidth(330); re |= ImGui::Combo(T("стиль"), &g_parkStyle, styles, 2); }
    ImGui::SetNextItemWidth(200); re |= ImGui::SliderFloat(T("шаг дорожек, м"), &g_parkStep, 24, 70, "%.0f");
    const char* kinds[] = { T("тропа"), T("гравий"), T("асфальт") };
    ImGui::SetNextItemWidth(200); ImGui::Combo(T("покрытие дорожек"), &g_parkPathKind, kinds, 3);
    re |= ImGui::Checkbox(T("фонтаны"), &g_parkFount);
    if (g_park.ok) { ImGui::SameLine(); ImGui::TextDisabled(g_park.water ? T("водоподстанция рядом есть") : T("нет водоподстанции в 240 м — без фонтанов")); }
    re |= ImGui::Checkbox(T("памятники и статуи"), &g_parkStatues);
    re |= ImGui::Checkbox(T("деревья"), &g_parkTrees);
    if (g_parkTrees) { ImGui::SameLine(); ImGui::SetNextItemWidth(160); re |= ImGui::SliderFloat(T("шаг деревьев, м"), &g_parkTreeStep, 5, 20, "%.0f"); }
    if (re && g_park.ok && !ImGui::IsMouseDown(0)) GenPark();
    else if (re && g_park.ok) g_parkDirty = true;
    if (g_parkDirty && g_park.ok && !ImGui::IsMouseDown(0)) { g_parkDirty = false; GenPark(); }
    if (!g_parkNote.empty()) ImGui::TextWrapped("%s", g_parkNote.c_str());
    ImGui::BeginDisabled(!g_park.ok || g_park.paths.empty() || eng::InstantBusy() || !eng::InstantSupported());
    if (ImGui::Button(T("Построить парк"), ImVec2(220, 0))) ParkBuild();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(T("Сбросить"), ImVec2(120, 0))) { g_park = Park(); g_parkNote.clear(); }
    ImGui::End();
}

// Square button under the planner's button: a tree.
void ParkToggleButton(ImVec2 pos) {
    const float sz = 54;
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4, 4));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    ImGui::Begin("##dp_parktoggle", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove);
    ImVec2 p = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##ptoggle", ImVec2(sz, sz))) g_parkOpen = !g_parkOpen;
    bool hov = ImGui::IsItemHovered();
    ImGui::SetItemTooltip(T("Парки: дорожки, фонтаны, памятники"));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 q(p.x + sz, p.y + sz);
    dl->AddRectFilled(ImVec2(p.x + 2, p.y + 3), ImVec2(q.x + 2, q.y + 3), IM_COL32(0, 0, 0, 70), 5);
    dl->AddRectFilled(p, q, g_parkOpen ? IM_COL32(250, 236, 200, 255) : hov ? IM_COL32(246, 234, 206, 255) : IM_COL32(233, 222, 196, 255), 5);
    dl->AddRect(p, q, g_parkOpen ? IM_COL32(52, 110, 56, 255) : IM_COL32(120, 92, 62, 255), 5, 0, g_parkOpen ? 3.0f : 1.5f);
    const ImU32 trunk = IM_COL32(110, 80, 50, 255), leaf = IM_COL32(60, 130, 60, 255), leaf2 = IM_COL32(90, 160, 80, 255);
    dl->AddRectFilled(ImVec2(p.x + 17, p.y + 30), ImVec2(p.x + 21, p.y + 46), trunk);
    dl->AddCircleFilled(ImVec2(p.x + 19, p.y + 22), 11, leaf);
    dl->AddRectFilled(ImVec2(p.x + 36, p.y + 34), ImVec2(p.x + 39, p.y + 46), trunk);
    dl->AddCircleFilled(ImVec2(p.x + 37.5f, p.y + 28), 8, leaf2);
    dl->AddLine(ImVec2(p.x + 6, p.y + 47), ImVec2(q.x - 6, p.y + 47), IM_COL32(200, 180, 140, 255), 2.5f);
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

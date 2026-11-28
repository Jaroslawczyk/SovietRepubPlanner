// ===== Industrial zone (included into ui.cpp inside its anonymous namespace, after parks.inl) =====
// The buildings of the production chain from the "Промышленность" tab are laid out in a zone the player outlines:
// bands of two rows facing a street (road connections towards it), the bands' streets joined by a cross street at
// the zone's start edge. Built with the same instant jobs as the district: streets cut at every driveway point (the
// game refuses a street end on the middle of another street), the buildings, then a driveway check / repair for
// each building (job kind 5). Not yet: utilities for the factories, logistics (storages, stations), joining the
// zone's streets to the game's roads.

struct IndItem { int type; float u, v, w, d; int rot; float ou, ov; float cu, cv; float rv = 0; };   // cu/cv: road connection, rv: its street
struct IndZone {
    bool ok = false;
    Area a;
    std::vector<IndItem> items;
    std::vector<IndItem> stops;          // bus stops on the zone streets (workers come by them)
    std::vector<PathSeg> links, crosses; // footpaths from the entrances to the street edge, and their crossings
    struct Conv { V2 a, b; float ha, hb; std::string res; };
    std::vector<Conv> convs;             // conveyors: output port of a producer -> input port of a consumer
    int linkMiss = 0;
    std::vector<PathSeg> roads;          // already cut into pieces
    bool access = false; PathSeg accessSeg{};   // street from a zone street end to the nearest end of a game road
    int wanted = 0, skipped = 0;
} g_indZone;
bool g_pickInd = false;
int  g_indRun = 0, g_indJobsB = 0, g_indJobsR = 0, g_indJobsD = 0;
float g_indSetback = 9, g_indGap = 6;
bool  g_indConv = false;              // conveyors between the chain's buildings - OFF: the game built none in the 2026-11-28 tests (rules unknown)
int   g_indJobsC = 0, g_indOkC = 0;
bool  g_indStops = true;              // bus stops on the zone streets + footpaths from the entrances
int   g_indJobsS = 0, g_indJobsP = 0, g_indOkS = 0, g_indOkP = 0;
bool  g_indNodes = true;              // put the service nodes (substations, heat exchanger) into the zone
std::string g_indNote;
const float kIndRoadHalf = 6;

bool IndNeedsDrive(const BuildingType& t) {
    return t.needsRoad && t.id.find("substation") == std::string::npos && t.id.find("endstation") == std::string::npos;
}
// the buildings of the current chain (counts rounded up), biggest first
std::vector<int> IndChainBuildings() {
    std::vector<int> out;
    static std::vector<std::string> prods = IndProducts();
    if (g_indImport.size() != prods.size()) g_indImport.assign(prods.size(), 0);
    if (g_indProduct < 0) for (size_t i = 0; i < prods.size(); ++i) if (prods[i] == "steel") g_indProduct = (int)i;
    if (g_indProduct < 0 || g_indProduct >= (int)prods.size()) return out;
    std::vector<ChainRow> rows;
    IndChain(prods[g_indProduct], g_indPerYear / 365.0f, 0, prods, rows);
    for (auto& r : rows) if (r.type >= 0) for (int k = 0; k < (int)ceilf(r.count - 0.01f) && out.size() < 60; ++k) out.push_back(r.type);
    const auto& all = catalog::All();
    // the zone's own service nodes (they serve every building within their radius: power 250 m, water / sewage
    // 250 m, heat 380 m); one of each kind that any factory of the chain needs
    if (g_indNodes && !out.empty()) {
        bool power = false, water = false, sewage = false, heat = false;
        for (int t : out) { power |= all[t].powerLoad > 0; water |= all[t].waterLoad > 0; sewage |= all[t].sewageLoad > 0; heat |= all[t].heatLoad > 0; }
        auto add = [&](const char* id) { for (size_t i = 0; i < all.size(); ++i) if (all[i].id == id) { out.push_back((int)i); return; } };
        if (power) add("eletric_substation");
        if (water) add("water_substation");
        if (sewage) add("sewage_substation");
        if (heat) add("heating_endstation_small");
    }
    std::stable_sort(out.begin(), out.end(), [&](int x, int y) { return std::max(all[x].sx, all[x].sz) > std::max(all[y].sx, all[y].sz); });
    return out;
}

// rotation whose road connection points along (0, want) in v; returns -1 without a road connection
int IndRot(const BuildingType& t, float want, const Conn** cOut) {
    int best = -1; float bv = 0.3f;
    for (auto& c : t.conns) {
        if (c.kind != 1) continue;
        for (int rot = 0; rot < 4; ++rot) {
            V2 n = ParkTurn(rot, c.dx, c.dz); float l = hypotf(n.u, n.v);
            if (l < 0.01f) continue;
            float s = n.v / l * want;
            if (s > bv) { bv = s; best = rot; *cOut = &c; }
        }
    }
    return best;
}

void GenIndustry() {
    IndZone& z = g_indZone; Area& a = z.a;
    z.items.clear(); z.roads.clear(); z.skipped = 0; z.access = false; z.convs.clear(); z.stops.clear(); z.links.clear(); z.crosses.clear(); z.linkMiss = 0;
    const auto& all = catalog::All();
    std::vector<int> todo = IndChainBuildings();
    z.wanted = (int)todo.size();
    if (todo.empty()) { g_indNote = T("Цепочка пуста: выберите продукт и выпуск."); Log("industry zone: the chain is empty"); return; }
    // the game's lines in the zone (roads, footpaths, pipes, wires): a building on one is refused (code 1); the
    // engine's own path collision does not report them, so they are read from the network managers
    std::vector<PathSeg> lines;
    for (int mo : { 0xf7a0, 0xf7a8, 0xf8b0, 0xf908, 0xf968, 0xfa18, 0xfa20, 0xfa98, 0xfaf0 }) {
        std::vector<std::vector<V3>> L; eng::ListNetLines(mo, L);
        for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) {
            V2 x = WorldToLocal(a, l[k]), y = WorldToLocal(a, l[k + 1]);
            if (std::max(x.u, y.u) < a.minU - 10 || std::min(x.u, y.u) > a.maxU + 10 || std::max(x.v, y.v) < a.minV - 10 || std::min(x.v, y.v) > a.maxV + 10) continue;
            lines.push_back({ x.u, x.v, y.u, y.v });
        }
    }
    auto groundOk = [&](float u0, float v0, float u1, float v1) {
        for (auto& l : lines) {                                   // rectangle against segment: sampled along the segment
            float len = hypotf(l.u2 - l.u1, l.v2 - l.v1); int n = std::max(1, (int)(len / 2));
            for (int i = 0; i <= n; ++i) {
                float u = l.u1 + (l.u2 - l.u1) * i / n, v = l.v1 + (l.v2 - l.v1) * i / n;
                if (u > u0 - 1 && u < u1 + 1 && v > v0 - 1 && v < v1 + 1) return false;
            }
        }
        for (float u = u0; u <= u1 + 0.01f; u += 5) for (float v = v0; v <= v1 + 0.01f; v += 5) {
            float uu = std::min(u, u1), vv = std::min(v, v1);
            if (!PolyContains(a.local, uu, vv)) return false;
            V3 w = LocalToWorld(a, uu, vv, 0);
            if (eng::Occupied(w.x, w.z)) return false;
        }
        return true;
    };
    auto corridorClear = [&](bool alongU, float fixed, float from, float to) {   // a street's strip free of game lines
        for (auto& l : lines) {
            float len = hypotf(l.u2 - l.u1, l.v2 - l.v1); int n = std::max(1, (int)(len / 2));
            for (int i = 0; i <= n; ++i) {
                float u = l.u1 + (l.u2 - l.u1) * i / n, v = l.v1 + (l.v2 - l.v1) * i / n;
                float along = alongU ? u : v, across = alongU ? v : u;
                if (along > from - 3 && along < to + 3 && fabsf(across - fixed) < kIndRoadHalf + 3) return false;
            }
        }
        return true;
    };
    auto clearTo = [&](float roadV, float from) {          // how far along u a street at roadV runs before a game line
        float lim = a.maxU - 4;
        for (auto& l : lines) {
            float len = hypotf(l.u2 - l.u1, l.v2 - l.v1); int n = std::max(1, (int)(len / 2));
            for (int i = 0; i <= n; ++i) {
                float u = l.u1 + (l.u2 - l.u1) * i / n, v = l.v1 + (l.v2 - l.v1) * i / n;
                if (u > from - 3 && fabsf(v - roadV) < kIndRoadHalf + 3) lim = std::min(lim, u - 4);
            }
        }
        return lim;
    };
    const float crossU = a.minU + 4 + kIndRoadHalf;          // the cross street along v
    const float rowStart = crossU + kIndRoadHalf + g_indSetback;
    std::vector<float> bandRoadV;
    std::vector<std::vector<float>> cutsAt;                    // per band: driveway points along its street
    std::vector<float> bandEndU, uLimitOf;
    float vStart = a.minV + 4;
    size_t next = 0;
    while (next < todo.size() && vStart < a.maxV - 20) {
        // the band's row depth: the deepest of the next buildings (rotated to face the street)
        float D = 0;
        for (size_t k = next; k < todo.size() && k < next + 6; ++k) { const Conn* c = nullptr; int r = IndRot(all[todo[k]], 1, &c); float d = (r & 1) ? all[todo[k]].sx : all[todo[k]].sz; if (r < 0) d = all[todo[k]].sz; D = std::max(D, d); }
        float roadV = vStart + D + g_indSetback + kIndRoadHalf;
        {   // the street position (up to 40 m further) with the longest run free of game lines
            float bestV = roadV, bestL = clearTo(roadV, crossU);
            for (float dv = 5; dv <= 40 && roadV + dv + kIndRoadHalf < a.maxV; dv += 5) { float l = clearTo(roadV + dv, crossU); if (l > bestL + 20) { bestL = l; bestV = roadV + dv; } }
            roadV = bestV;
        }
        if (roadV + kIndRoadHalf > a.maxV) break;
        const float uLimit = clearTo(roadV, crossU);
        float u[2] = { rowStart, rowStart };
        std::vector<float> cuts; float endU = rowStart;
        bool any = false;
        for (size_t k = next; k < todo.size();) {
            int t = todo[k];
            bool placed = false;
            int first = u[1] < u[0] ? 1 : 0;                         // the shorter row first: both sides of the street fill
            for (int si = 0; si < 2 && !placed; ++si) {
                int side = si ? 1 - first : first;                    // 0 = south row (faces +v), 1 = north row (faces -v)
                const Conn* c = nullptr;
                int rot = IndRot(all[t], side == 0 ? 1.0f : -1.0f, &c);
                if (rot < 0) { rot = side == 0 ? 0 : 2; c = nullptr; }
                float w = (rot & 1) ? all[t].sz : all[t].sx, d = (rot & 1) ? all[t].sx : all[t].sz;
                float frontV = side == 0 ? roadV - kIndRoadHalf - g_indSetback : roadV + kIndRoadHalf + g_indSetback;
                float cv = side == 0 ? frontV - d / 2 : frontV + d / 2;
                for (float cu = u[side] + w / 2; cu + w / 2 < uLimit; cu += 5) {
                    if (side == 1 && roadV + kIndRoadHalf + g_indSetback + d > a.maxV) break;
                    if (!groundOk(cu - w / 2 - 2, cv - d / 2 - 2, cu + w / 2 + 2, cv + d / 2 + 2)) continue;
                    V2 off = ParkTurn(rot, all[t].cx, all[t].cz);
                    IndItem it{ t, cu, cv, w, d, rot, cu - off.u, cv - off.v, cu, cv, roadV };
                    if (c) { V2 o = ParkTurn(rot, c->x, c->z); it.cu = it.ou + o.u; it.cv = it.ov + o.v; }
                    z.items.push_back(it);
                    { V3 wp = LocalToWorld(a, it.ou, it.ov, 0); Log("industry zone: '%s' rot %d at %.0f %.0f, %.0f x %.0f m, row %s, front %.1f m from the street axis", all[t].id.c_str(), rot, wp.x, wp.z, w, d, side ? "north" : "south", fabsf(frontV - roadV)); }
                    cuts.push_back(it.cu);
                    u[side] = cu + w / 2 + g_indGap;
                    endU = std::max(endU, cu + w / 2);
                    placed = true; any = true;
                    break;
                }
            }
            if (placed) { todo.erase(todo.begin() + k); continue; }
            ++k;                                                    // does not fit in this band: try the next building
        }
        if (any) { bandRoadV.push_back(roadV); cutsAt.push_back(cuts); bandEndU.push_back(endU); uLimitOf.push_back(uLimit + 4); }
        vStart = roadV + kIndRoadHalf + g_indSetback + D + 10;
        if (!any && next >= todo.size()) break;
    }
    z.skipped = (int)todo.size();
    // streets: each band's street from the cross street to past its last building, cut at the driveway points
    // (merged when closer than 10 m), the cross street cut at every band street
    auto addCut = [&](bool alongU, float fixed, float from, float to, std::vector<float> cuts) {
        cuts.push_back(from); cuts.push_back(to);
        std::sort(cuts.begin(), cuts.end());
        std::vector<float> c2;
        for (float x : cuts) { if (x < from - 0.01f || x > to + 0.01f) continue; if (c2.empty() || x - c2.back() >= 10) c2.push_back(x); else if (x == to) c2.back() = to; }
        for (size_t i = 0; i + 1 < c2.size(); ++i) {            // pieces of at most 50 m
            int n = std::max(1, (int)ceilf((c2[i + 1] - c2[i]) / 50));
            for (int k = 0; k < n; ++k) {
                float x0 = c2[i] + (c2[i + 1] - c2[i]) * k / n, x1 = c2[i] + (c2[i + 1] - c2[i]) * (k + 1) / n;
                z.roads.push_back(alongU ? PathSeg{ x0, fixed, x1, fixed } : PathSeg{ fixed, x0, fixed, x1 });
            }
        }
    };
    for (size_t b = 0; b < bandRoadV.size(); ++b) addCut(true, bandRoadV[b], crossU, std::min(bandEndU[b] + 25, uLimitOf[b]), cutsAt[b]);   // 25 m past the last building: the access street starts clear of the construction sites
    if (bandRoadV.size() > 1) {
        if (corridorClear(false, crossU, bandRoadV.front(), bandRoadV.back())) addCut(false, crossU, bandRoadV.front(), bandRoadV.back(), bandRoadV);
        else Log("industry zone: the cross street would cross a game line - the bands stay apart");
    }
    // Stops: workers come by bus. Each band street gets as many stops as its length needs for the walking distance of
    // the district panel, spread evenly and kept off the driveways; the street is cut where a stop stands (the stop's
    // road connections are the joints, as in the district).
    {
        int stopType = -1;
        for (size_t t = 0; t < all.size(); ++t) if (kStopIds[g_stopKind][0] && all[t].id == kStopIds[g_stopKind]) stopType = (int)t;
        if (stopType >= 0 && g_indStops) {
            const BuildingType& st = all[stopType];
            float hl = 0; for (auto& c : st.conns) if (c.kind == 1) hl = std::max(hl, fabsf(c.x));
            if (hl < 5) hl = st.sx / 2;
            for (size_t b = 0; b < bandRoadV.size(); ++b) {
                float L = crossU + kIndRoadHalf + hl + 12, R = std::min(bandEndU[b] + 25, uLimitOf[b]) - hl - 12;
                if (R <= L) continue;
                int n = std::max(1, (int)ceilf((R - L) / (g_walk * 1.2f)));
                for (int k = 0; k < n; ++k) {
                    float su = L + (R - L) * (k + 0.5f) / n, best = -1;
                    for (float d = 0; d < 60 && best < 0; d += 4) for (int sg = -1; sg <= 1; sg += 2) {
                        float u = su + sg * d; bool bad = u < L || u > R;
                        for (float cu : cutsAt[b]) if (fabsf(cu - u) < hl + 8) bad = true;
                        if (!bad) { best = u; break; }
                    }
                    if (best < 0) continue;
                    IndItem it{ stopType, best + st.cx, bandRoadV[b] + st.cz, st.sx, st.sz, 0, best, bandRoadV[b], best, bandRoadV[b], bandRoadV[b] };
                    z.stops.push_back(it);
                    std::vector<PathSeg> cut;
                    for (auto& rd : z.roads) {
                        bool here = fabsf(rd.v1 - bandRoadV[b]) < 0.5f && fabsf(rd.v2 - bandRoadV[b]) < 0.5f && best + hl > std::min(rd.u1, rd.u2) && best - hl < std::max(rd.u1, rd.u2);
                        if (!here) { cut.push_back(rd); continue; }
                        float a0 = std::min(rd.u1, rd.u2), b0 = std::max(rd.u1, rd.u2);
                        if (best - hl - a0 >= 9) cut.push_back({ a0, rd.v1, best - hl, rd.v1 });
                        if (b0 - best - hl >= 9) cut.push_back({ best + hl, rd.v1, b0, rd.v1 });
                    }
                    z.roads.swap(cut);
                }
            }
        }
        // footpaths: from a pedestrian entrance that looks towards its street, 3 m out, then straight to 2 m past the
        // street's edge; and a crossing over the street (the game joins a footpath to a road only by a crossing)
        for (auto& it : z.items) {
            const BuildingType& t = all[it.type];
            bool done = false, has = false;
            for (auto& c : t.conns) {
                if (c.kind != 0 || done) continue;
                has = true;
                V2 o = ParkTurn(it.rot, c.x, c.z); o.u += it.ou; o.v += it.ov;
                V2 n = ParkTurn(it.rot, c.dx, c.dz); float nl = hypotf(n.u, n.v);
                if (nl < 0.01f) continue;
                n.u /= nl; n.v /= nl;
                float toward = it.rv > o.v ? 1.0f : -1.0f;
                if (n.v * toward < 0.3f) continue;               // the entrance looks away from the street
                V2 P{ o.u + n.u * 3, o.v + n.v * 3 };
                float edge = it.rv - toward * (kIndRoadHalf + 2), farV = it.rv + toward * (kIndRoadHalf + 2);
                bool clash = false;                                 // not onto a driveway point
                for (auto& o2 : z.items) if (fabsf(o2.cu - P.u) < 4 && fabsf(o2.rv - it.rv) < 0.5f) clash = true;
                for (auto& sp : z.stops) if (fabsf(sp.ou - P.u) < 12 && fabsf(sp.rv - it.rv) < 0.5f) clash = true;
                if (clash || fabsf(edge - o.v) < 5) continue;
                z.links.push_back({ o.u, o.v, P.u, P.v });
                z.links.push_back({ P.u, P.v, P.u, edge });
                z.crosses.push_back({ P.u, edge, P.u, farV });
                done = true;
            }
            if (has && !done) ++z.linkMiss;
        }
        Log("industry zone: %d stops, %d footpath pieces, %d crossings, %d buildings without a straight footpath to their street", (int)z.stops.size(), (int)z.links.size(), (int)z.crosses.size(), z.linkMiss);
    }
    // Conveyors (user, 2026-11-28: "connect the chains with conveyors"): every producer of a resource the chain moves on
    // conveyors (both ends have conveyor ports) is joined to the nearest consumer of that resource, from its free output
    // port to the consumer's nearest free input port. Resources that leave by truck (no conveyor port) are not.
    if (g_indConv) {
        auto ports = [&](const IndItem& it, int kind) {
            std::vector<std::pair<V2, float>> v;
            for (auto& c : all[it.type].conns) if (c.kind == kind) { V2 o = ParkTurn(it.rot, c.x, c.z); v.push_back({ { it.ou + o.u, it.ov + o.v }, c.y }); }
            return v;
        };
        std::vector<std::vector<char>> usedIn(z.items.size()), usedOut(z.items.size());
        for (size_t i = 0; i < z.items.size(); ++i) { usedIn[i].assign(ports(z.items[i], 12).size(), 0); usedOut[i].assign(ports(z.items[i], 13).size(), 0); }
        for (size_t pi = 0; pi < z.items.size(); ++pi) {
            const BuildingType& pt = all[z.items[pi].type];
            auto outs = ports(z.items[pi], 13);
            if (outs.empty()) continue;
            for (auto& pr : pt.prod) {
                float best = 1e9f; size_t bc = 0; int bo = -1, bi = -1;
                for (size_t ci = 0; ci < z.items.size(); ++ci) {
                    if (ci == pi) continue;
                    bool needs = false; for (auto& cs : all[z.items[ci].type].cons) if (cs.first == pr.first) needs = true;
                    if (!needs) continue;
                    auto ins = ports(z.items[ci], 12);
                    for (size_t o = 0; o < outs.size(); ++o) if (!usedOut[pi][o])
                        for (size_t k = 0; k < ins.size(); ++k) if (!usedIn[ci][k]) {
                            float d = hypotf(ins[k].first.u - outs[o].first.u, ins[k].first.v - outs[o].first.v);
                            if (d < best) { best = d; bc = ci; bo = (int)o; bi = (int)k; }
                        }
                }
                if (bo < 0) continue;
                auto ins = ports(z.items[bc], 12);
                usedOut[pi][bo] = 1; usedIn[bc][bi] = 1;
                z.convs.push_back({ outs[bo].first, ins[bi].first, outs[bo].second, ins[bi].second, pr.first });
                Log("industry zone: conveyor %s '%s' -> '%s', %.0f m", pr.first.c_str(), pt.id.c_str(), all[z.items[bc].type].id.c_str(), best);
            }
        }
    }
    // access: the zone's loose street ends against the ends of the game's road pieces (a street end on the middle of
    // another street is refused, an end on an end joins); the shortest free straight way, 9..400 m
    {
        std::vector<V2> zEnds;
        for (auto& r : z.roads) for (int e = 0; e < 2; ++e) {
            V2 p = e ? V2{ r.u2, r.v2 } : V2{ r.u1, r.v1 }; int n = 0;
            for (auto& q : z.roads) n += (fabsf(q.u1 - p.u) + fabsf(q.v1 - p.v) < 0.1f) + (fabsf(q.u2 - p.u) + fabsf(q.v2 - p.v) < 0.1f);
            if (n == 1) zEnds.push_back(p);
        }
        std::vector<std::vector<V3>> L; eng::ListNetLines(0xf7a0, L);
        float best = 400, anyBest = 400; PathSeg anySeg{};
        for (auto& l : L) for (int e = 0; e < 2 && l.size() >= 2; ++e) {
            V2 g = WorldToLocal(a, e ? l.back() : l.front());
            for (auto& ze : zEnds) {
                float d = hypotf(g.u - ze.u, g.v - ze.v);
                if (d < 9) continue;
                if (d < anyBest) { anyBest = d; anySeg = { ze.u, ze.v, g.u, g.v }; }
                if (d >= best) continue;
                bool clear = true;
                for (float t = 10; t < d - 10 && clear; t += 5) {
                    float u = ze.u + (g.u - ze.u) * t / d, v = ze.v + (g.v - ze.v) * t / d;
                    V3 w = LocalToWorld(a, u, v, 0);
                    if (eng::Occupied(w.x, w.z)) clear = false;
                    for (auto& it : z.items) if (fabsf(u - it.u) < it.w / 2 + 3 && fabsf(v - it.v) < it.d / 2 + 3) clear = false;
                }
                if (clear) { best = d; z.access = true; z.accessSeg = { ze.u, ze.v, g.u, g.v }; }
            }
        }
        if (!z.access && anyBest < 400) { z.access = true; z.accessSeg = anySeg; }
        Log("industry zone: %d loose street ends, %d game road pieces, access %s (%.0f m)", (int)zEnds.size(), (int)L.size(), z.access ? "found" : "none", z.access ? best : 0.0f);
    }
    z.ok = true;
    char b[220];
    snprintf(b, sizeof(b), T("Размещено зданий %d из %d, остановок %d, улиц %d отрезков%s"), (int)z.items.size(), z.wanted, (int)z.stops.size(), (int)z.roads.size(),
             z.skipped ? T(" — остальные не поместились, увеличьте зону") : "");
    g_indNote = b;
    g_indNote += z.access ? T(" Выезд к дороге игры построится.") : T(" Дороги игры в 400 м нет — присоедините улицу сами.");
    Log("industry zone: %d of %d buildings placed, %d bands, %d street pieces", (int)z.items.size(), z.wanted, (int)bandRoadV.size(), (int)z.roads.size());
}

void SetIndArea(const std::vector<V3>& pts) {
    IndZone& z = g_indZone;
    z = IndZone();
    Area& a = z.a; a.ok = true; a.pts = pts;
    size_t n = pts.size(), best = 0; float bl = -1;
    for (size_t i = 0; i < n; ++i) { const V3 &x = pts[i], &y = pts[(i + 1) % n]; float l = hypotf(y.x - x.x, y.z - x.z); if (l > bl) { bl = l; best = i; } }
    const V3 &x = pts[best], &y = pts[(best + 1) % n];
    a.ux = (y.x - x.x) / bl; a.uz = (y.z - x.z) / bl; a.vx = -a.uz; a.vz = a.ux; a.o = x;
    a.minU = a.minV = 1e9f; a.maxU = a.maxV = -1e9f;
    for (auto& q : pts) { V2 l = WorldToLocal(a, q); a.local.push_back(l); a.minU = std::min(a.minU, l.u); a.maxU = std::max(a.maxU, l.u); a.minV = std::min(a.minV, l.v); a.maxV = std::max(a.maxV, l.v); }
    GenIndustry();
}

void IndBuild() {
    IndZone& z = g_indZone;
    if (eng::InstantBusy() || !z.ok) return;
    const auto& all = catalog::All();
    std::vector<eng::InstantJob> jobs;
    // order (user, 2026-11-28): stops (joints of the streets), the zone streets and the access street, the buildings,
    // their driveways, the footpaths; crossings wait until their street is finished
    for (auto& it : z.stops) {
        eng::InstantJob j; j.kind = 0; j.type = all[it.type].id; j.a = LocalToWorld(z.a, it.ou, it.ov, 0);
        j.rot = g_buildRotSign * (atan2f(z.a.uz, z.a.ux) + it.rot * kPi / 2); jobs.push_back(j);
    }
    g_indJobsS = (int)jobs.size();
    for (auto& r : z.roads) {
        if (hypotf(r.u2 - r.u1, r.v2 - r.v1) < 9) continue;    // the game refuses roads under ~9 m
        eng::InstantJob j; j.kind = 1; j.lineType = 1;         // asphalt
        j.a = LocalToWorld(z.a, r.u1, r.v1, 0); j.b = LocalToWorld(z.a, r.u2, r.v2, 0);
        jobs.push_back(j);
    }
    if (z.access) {                                             // an access job per loose zone end (one group: the first built wins)
        static int group = 1000; ++group;
        for (auto& r : z.roads) for (int e = 0; e < 2; ++e) {
            float pu = e ? r.u2 : r.u1, pv = e ? r.v2 : r.v1; int n = 0;
            for (auto& q : z.roads) n += (fabsf(q.u1 - pu) + fabsf(q.v1 - pv) < 0.1f) + (fabsf(q.u2 - pu) + fabsf(q.v2 - pv) < 0.1f);
            if (n != 1) continue;
            eng::InstantJob j; j.kind = 7; j.lineType = 1; j.chain = group;
            j.a = LocalToWorld(z.a, pu, pv, 0); j.b = LocalToWorld(z.a, e ? r.u1 : r.u2, e ? r.v1 : r.v2, 0);
            jobs.push_back(j);
        }
    }
    g_indJobsR = (int)jobs.size() - g_indJobsS;
    for (auto& it : z.items) {
        eng::InstantJob j; j.kind = 0; j.type = all[it.type].id;
        j.a = LocalToWorld(z.a, it.ou, it.ov, 0);
        j.rot = g_buildRotSign * (atan2f(z.a.uz, z.a.ux) + it.rot * kPi / 2);
        jobs.push_back(j);
    }
    g_indJobsB = (int)z.items.size();
    int nd = 0;
    for (auto& it : z.items) {
        if (!IndNeedsDrive(all[it.type])) continue;             // service nodes work without a driveway
        eng::InstantJob j; j.kind = 5; j.a = LocalToWorld(z.a, it.ou, it.ov, 0); j.lineType = 1;
        jobs.push_back(j); ++nd;
    }
    g_indJobsD = nd;
    for (auto& c : z.convs) {                                   // after the buildings: the ports exist
        eng::InstantJob j; j.kind = 12; j.a = LocalToWorld(z.a, c.a.u, c.a.v, 0); j.b = LocalToWorld(z.a, c.b.u, c.b.v, 0); j.ha = c.ha; j.hb = c.hb;
        jobs.push_back(j);
    }
    g_indJobsC = (int)z.convs.size();
    for (auto& l : z.links) {
        if (hypotf(l.u2 - l.u1, l.v2 - l.v1) < 2) continue;
        eng::InstantJob j; j.kind = 2; j.lineType = g_pathKind - 1;
        j.a = LocalToWorld(z.a, l.u1, l.v1, 0); j.b = LocalToWorld(z.a, l.u2, l.v2, 0); jobs.push_back(j);
    }
    g_indJobsP = (int)jobs.size() - g_indJobsS - g_indJobsR - g_indJobsB - g_indJobsD - g_indJobsC;
    for (auto& c : z.crosses) {
        eng::InstantJob j; j.kind = 2; j.lineType = g_pathKind - 1;
        j.a = LocalToWorld(z.a, c.u1, c.v1, 0); j.b = LocalToWorld(z.a, c.u2, c.v2, 0); g_crossPending.push_back(j);
    }
    eng::QueueInstant(jobs);
    g_indRun = 1;
    Log("industry build: %d stops, %d street pieces, %d buildings, %d driveway checks, %d footpath pieces queued, %d crossings waiting", g_indJobsS, g_indJobsR, g_indJobsB, g_indJobsD, g_indJobsP, (int)z.crosses.size());
}

std::vector<int> g_indRetry;            // items refused for uneven ground: levelled, then built again
int g_indOkR = 0, g_indOkB = 0, g_indOkD = 0;
void IndTick() {
    IndZone& z = g_indZone; const auto& all = catalog::All();
    if (!g_open) CrossTick();                           // the pending crossings (district and zone) also when the panel is closed
    if (g_indRun == 1 && !eng::InstantBusy()) {
        std::vector<int> c; eng::InstantResults(c);
        g_indOkR = g_indOkB = g_indOkD = g_indOkS = g_indOkP = g_indOkC = 0; g_indRetry.clear();
        const int S = g_indJobsS, R = S + g_indJobsR, B = R + g_indJobsB, D = B + g_indJobsD, C = D + g_indJobsC;
        for (size_t i = 0; i < c.size(); ++i) {
            int ii = (int)i;
            if (ii < S) g_indOkS += c[i] == -1;
            else if (ii < R) g_indOkR += c[i] == 1 || c[i] == 2;
            else if (ii < B) { int k = ii - R; if (c[i] == -1) ++g_indOkB; else if (c[i] == 10 && k < (int)z.items.size()) g_indRetry.push_back(k); }
            else if (ii < D) g_indOkD += c[i] == 1;
            else if (ii < C) g_indOkC += c[i] == 1;
            else g_indOkP += c[i] == 1;
        }
        if (!g_indRetry.empty()) {                       // level a pad under each (mean height, 4 m margin), then retry
            std::vector<V3> pts;
            for (int k : g_indRetry) {
                const IndItem& it = z.items[k]; float h = 0; int n = 0;
                for (float du = -it.w / 2; du <= it.w / 2 + 0.01f; du += 5) for (float dv = -it.d / 2; dv <= it.d / 2 + 0.01f; dv += 5) { V3 w = LocalToWorld(z.a, it.u + du, it.v + dv, 0); h += eng::TerrainHeight(w.x, w.z); ++n; }
                h /= std::max(1, n);
                for (float du = -it.w / 2 - 4; du <= it.w / 2 + 4.01f; du += 2.5f) for (float dv = -it.d / 2 - 4; dv <= it.d / 2 + 4.01f; dv += 2.5f) { V3 w = LocalToWorld(z.a, it.u + du, it.v + dv, 0); pts.push_back({ w.x, h, w.z }); }
                Log("industry: '%s' refused for uneven ground - levelling a pad at %.1f m", all[it.type].id.c_str(), h);
            }
            eng::QueueLevel(pts);
            g_indRun = 2; g_indNote = T("Выравнивание земли под заводами…");
            return;
        }
        g_indRun = 4;
    }
    if (g_indRun == 2 && !eng::InstantBusy() && !eng::LevelPending()) {
        std::vector<eng::InstantJob> jobs;
        for (int k : g_indRetry) {
            const IndItem& it = z.items[k];
            eng::InstantJob j; j.kind = 0; j.type = all[it.type].id; j.a = LocalToWorld(z.a, it.ou, it.ov, 0);
            j.rot = g_buildRotSign * (atan2f(z.a.uz, z.a.ux) + it.rot * kPi / 2); jobs.push_back(j);
        }
        for (int k : g_indRetry) { if (!IndNeedsDrive(all[z.items[k].type])) continue; eng::InstantJob j; j.kind = 5; j.a = LocalToWorld(z.a, z.items[k].ou, z.items[k].ov, 0); j.lineType = 1; jobs.push_back(j); }
        eng::QueueInstant(jobs);
        g_indRun = 3;
        return;
    }
    if (g_indRun == 3 && !eng::InstantBusy()) {
        std::vector<int> c; eng::InstantResults(c);
        size_t n = g_indRetry.size();
        for (size_t i = 0; i < c.size(); ++i) { if (i < n) g_indOkB += c[i] == -1; else g_indOkD += c[i] == 1; }
        Log("industry: after levelling %d of %d buildings placed", (int)std::count(c.begin(), c.begin() + std::min(n, c.size()), -1), (int)n);
        g_indRun = 4;
    }
    if (g_indRun == 4) {
        char t[280]; snprintf(t, sizeof(t), T("Построено: остановок %d/%d, улиц %d/%d, зданий %d/%d, подъездов %d/%d, конвейеров %d/%d, дорожек %d/%d (переходы — когда улицы достроят)"), g_indOkS, g_indJobsS, g_indOkR, g_indJobsR, g_indOkB, g_indJobsB, std::min(g_indOkD, g_indJobsD), g_indJobsD, g_indOkC, g_indJobsC, g_indOkP, g_indJobsP);
        g_indNote = t; g_indRun = 0;
        Log("industry summary: stops %d/%d, streets %d/%d, buildings %d/%d, driveways %d/%d, conveyors %d/%d, footpaths %d/%d", g_indOkS, g_indJobsS, g_indOkR, g_indJobsR, g_indOkB, g_indJobsB, std::min(g_indOkD, g_indJobsD), g_indJobsD, g_indOkC, g_indJobsC, g_indOkP, g_indJobsP);
        diag::Count("industry.buildings_all_ok", g_indOkB == g_indJobsB);
        diag::Count("industry.driveways_all_ok", g_indOkD >= g_indJobsD);
        diag::DumpNow("industry build finished");
    }
    // test: DistrictPlanner.indtest = a 400 x 260 m zone at the view centre for the current chain, laid out and built
    static DWORD last = 0;
    if (GetTickCount() - last > 1000 && eng::Ready()) {
        last = GetTickCount();
        {   std::wstring xf = GameDir() + L"DistrictPlanner.dragworld"; // debug: "x1 z1 x2 z2" - drag the current game tool there with the real mouse
            float c4[4]; FILE* f = _wfopen(xf.c_str(), L"r"); int got = f ? fscanf(f, "%f %f %f %f", &c4[0], &c4[1], &c4[2], &c4[3]) : 0; if (f) fclose(f);
            if (got == 4 && DeleteFileW(xf.c_str())) {
                LineJob job; V3 A{ c4[0], 0, c4[1] }, B{ c4[2], 0, c4[3] }; A.y = eng::TerrainHeight(A.x, A.z); B.y = eng::TerrainHeight(B.x, B.z);
                bool ok = Clickable(A) && Clickable(B);
                auto step = [&](const V3& w, int action, int frames) { job.pos.push_back(w); job.action.push_back(action); job.frames.push_back(frames); };
                V3 mid{ (A.x + B.x) / 2, (A.y + B.y) / 2, (A.z + B.z) / 2 };
                step(A, 0, 20); step(A, 3, 12); step(mid, 3, 12); step(B, 3, 20); step(B, 0, 10);
                Log("dragworld %.0f %.0f -> %.0f %.0f: %s", A.x, A.z, B.x, B.z, ok ? "dragging" : "a point is off screen");
                if (ok) { ImVec2 d = ImGui::GetIO().DisplaySize; eng::StartScript(job.pos, job.action, job.frames, d.x, d.y); }
            }
        }
        {   std::wstring xf = GameDir() + L"DistrictPlanner.xremove";  // debug: "x1 z1 x2 z2" - remove a footpath stretch
            float c4[4]; FILE* f = _wfopen(xf.c_str(), L"r"); int got = f ? fscanf(f, "%f %f %f %f", &c4[0], &c4[1], &c4[2], &c4[3]) : 0; if (f) fclose(f);
            if (got == 4 && DeleteFileW(xf.c_str()) && !eng::InstantBusy()) { eng::InstantJob j; j.kind = 10; j.a = { c4[0], 0, c4[1] }; j.b = { c4[2], 0, c4[3] }; eng::QueueInstant({ j }); }
        }
        {   std::wstring xf = GameDir() + L"DistrictPlanner.xprobe";   // debug: "x1 z1 x2 z2" - probe a road piece
            float c4[4]; FILE* f = _wfopen(xf.c_str(), L"r"); int got = f ? fscanf(f, "%f %f %f %f", &c4[0], &c4[1], &c4[2], &c4[3]) : 0; if (f) fclose(f);
            if (got == 4 && DeleteFileW(xf.c_str()) && !eng::InstantBusy()) { eng::InstantJob j; j.kind = 9; j.a = { c4[0], 0, c4[1] }; j.b = { c4[2], 0, c4[3] }; eng::QueueInstant({ j }); }
        }
        if (DeleteFileW((GameDir() + L"DistrictPlanner.xtest").c_str()) && !eng::InstantBusy()) {   // experiment: road meets footpath
            V3 c; if (ViewCentre(c)) { eng::InstantJob j; j.kind = 8; j.a = c; eng::QueueInstant({ j }); }
        }
        std::wstring tf = GameDir() + L"DistrictPlanner.indtest";
        char want[64] = "";                                     // optional: the product name inside the flag file
        if (FILE* f = _wfopen(tf.c_str(), L"r")) { if (fscanf(f, "%63s", want) != 1) want[0] = 0; fclose(f); }
        if (DeleteFileW(tf.c_str())) {
            if (want[0]) { auto prods = IndProducts(); for (size_t i = 0; i < prods.size(); ++i) if (prods[i] == want) g_indProduct = (int)i; Log("indtest: product '%s'", want); }
            V3 c; if (ViewCentre(c)) {
                // the zone stands beside the middle of the game road nearest to the view (a piece of 40 m or more), 40 m
                // off it, its streets running away from the road - the access is a short T onto the road
                std::vector<std::vector<V3>> L; eng::ListNetLines(0xf7a0, L);
                std::vector<PathSeg> allLines;                  // every game line, world x/z, for the emptiness score
                for (int mo : { 0xf7a0, 0xf968, 0xfa18, 0xfa20, 0xfa98, 0xfaf0 }) { std::vector<std::vector<V3>> M; eng::ListNetLines(mo, M);
                    for (auto& l : M) for (size_t k = 0; k + 1 < l.size(); ++k) allLines.push_back({ l[k].x, l[k].z, l[k + 1].x, l[k + 1].z }); }
                std::vector<std::pair<float, size_t>> cand;
                for (size_t i = 0; i < L.size(); ++i) {
                    auto& l = L[i]; if (l.size() < 2) continue;
                    float len = hypotf(l.back().x - l.front().x, l.back().z - l.front().z);
                    if (len < 40) continue;
                    if (hypotf((l.front().x + l.back().x) / 2 - c.x, (l.front().z + l.back().z) / 2 - c.z) > 2000) continue;   // the republic's border is not far away (test 2026-11-28 landed outside it)
                    cand.push_back({ hypotf((l.front().x + l.back().x) / 2 - c.x, (l.front().z + l.back().z) / 2 - c.z), i });
                }
                std::sort(cand.begin(), cand.end());
                float bestScore = 1e9f, bd = 0; bool found = false; V3 P{}, t{ 1, 0, 0 }, n{ 0, 0, 1 };
                for (size_t ci = 0; ci < cand.size() && ci < 40; ++ci) {
                    auto& l = L[cand[ci].second];
                    float len = hypotf(l.back().x - l.front().x, l.back().z - l.front().z);
                    V3 m{ (l.front().x + l.back().x) / 2, 0, (l.front().z + l.back().z) / 2 }, tt{ (l.back().x - l.front().x) / len, 0, (l.back().z - l.front().z) / len };
                    for (int sg = -1; sg <= 1; sg += 2) {
                        V3 nn{ -tt.z * sg, 0, tt.x * sg };
                        int bad = 0;
                        for (float a2 = 40; a2 <= 440; a2 += 20) for (float b2 = -120; b2 <= 120; b2 += 20) {
                            float x = m.x + nn.x * a2 + tt.x * b2, zz = m.z + nn.z * a2 + tt.z * b2;
                            if (eng::Occupied(x, zz)) bad += 3;
                            for (auto& q : allLines) {
                                float du = q.u2 - q.u1, dv = q.v2 - q.v1, l2 = du * du + dv * dv;
                                float k = l2 > 0 ? std::clamp(((x - q.u1) * du + (zz - q.v1) * dv) / l2, 0.0f, 1.0f) : 0;
                                if (hypotf(q.u1 + du * k - x, q.v1 + dv * k - zz) < 12) { ++bad; break; }
                            }
                        }
                        if (bad < bestScore) { bestScore = (float)bad; P = m; t = tt; n = nn; bd = cand[ci].first; found = true; }
                    }
                }
                if (found) Log("indtest: road middle at %.0f %.0f (%.0f m from the view), obstacle score %.0f", P.x, P.z, bd, bestScore);
                if (found) ViewGoTo(P.x + n.x * 60, P.z + n.z * 60);      // the view goes to the zone's road side
                else P = c;
                auto Q = [&](float a2, float b2) { return V3{ P.x + n.x * a2 + t.x * b2, 0, P.z + n.z * a2 + t.z * b2 }; };
                std::vector<V3> pts = { Q(40, -120), Q(440, -120), Q(440, 120), Q(40, 120) };
                for (auto& q : pts) q.y = eng::TerrainHeight(q.x, q.z);
                SetIndArea(pts);
                IndBuild();
            }
        }
    }
}

void DrawIndustry() {
    IndZone& z = g_indZone;
    if (!z.ok) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    DrawPolyline(dl, [&] { auto o = z.a.pts; if (!o.empty()) o.push_back(o[0]); for (auto& q : o) q.y = eng::TerrainHeight(q.x, q.z) + 0.3f; return o; }(), IM_COL32(230, 150, 60, 210), 2.0f);
    for (auto& r : z.roads) DrawPolyline(dl, Sample(z.a, r.u1, r.v1, r.u2, r.v2), IM_COL32(90, 90, 90, 230), 6.0f);
    for (auto& l : z.links) DrawPolyline(dl, Sample(z.a, l.u1, l.v1, l.u2, l.v2), IM_COL32(225, 200, 150, 240), 3.0f);
    for (auto& c : z.convs) DrawPolyline(dl, Sample(z.a, c.a.u, c.a.v, c.b.u, c.b.v), IM_COL32(230, 210, 40, 240), 4.0f);
    for (auto& l : z.crosses) DrawPolyline(dl, Sample(z.a, l.u1, l.v1, l.u2, l.v2), IM_COL32(255, 255, 255, 220), 3.0f);
    for (auto& sp : z.stops) { ImVec2 q; if (Proj(LocalToWorld(z.a, sp.ou, sp.ov), q)) { dl->AddRectFilled(ImVec2(q.x - 7, q.y - 7), ImVec2(q.x + 7, q.y + 7), IM_COL32(40, 110, 220, 230)); dl->AddText(ImVec2(q.x - 4, q.y - 8), IM_COL32(255, 255, 255, 255), "A"); } }
    if (z.access) DrawPolyline(dl, Sample(z.a, z.accessSeg.u1, z.accessSeg.v1, z.accessSeg.u2, z.accessSeg.v2), IM_COL32(60, 60, 160, 230), 6.0f);
    for (auto& it : z.items) {
        V3 c[4] = { LocalToWorld(z.a, it.u - it.w / 2, it.v - it.d / 2), LocalToWorld(z.a, it.u + it.w / 2, it.v - it.d / 2),
                    LocalToWorld(z.a, it.u + it.w / 2, it.v + it.d / 2), LocalToWorld(z.a, it.u - it.w / 2, it.v + it.d / 2) };
        ImVec2 s[4]; bool ok = true;
        for (int k = 0; k < 4; ++k) ok &= Proj(c[k], s[k]);
        if (!ok) continue;
        dl->AddQuadFilled(s[0], s[1], s[2], s[3], IM_COL32(200, 120, 60, 150));
        dl->AddQuad(s[0], s[1], s[2], s[3], IM_COL32(40, 20, 10, 255), 1.5f);
        ImVec2 cp; if (Proj(LocalToWorld(z.a, it.cu, it.cv), cp)) dl->AddCircleFilled(cp, 4, IM_COL32(60, 60, 60, 255));
    }
}

void IndZoneUi() {
    ImGui::SeparatorText(T("Промзона на карте"));
    ImGui::TextWrapped("%s", T("Отметьте зону: здания цепочки встанут рядами вдоль улиц, въездами к улице. Подъезды проверяются после постройки, неровная земля под заводами выравнивается, улица зоны присоединяется к ближайшей дороге игры, если игра принимает путь. Узлы сетей ставятся в зону; линии к ним от источников и склады пока не строятся."));
    ImGui::BeginDisabled(!eng::Ready());
    const char* names[3] = { T("Прямоугольник"), T("Многоугольник"), T("Кисть") };
    for (int t = 0; t < 3; ++t) {
        if (t) ImGui::SameLine();
        bool active = g_pick && g_pickInd && g_drawTool == t;
        if (ImGui::Button(active ? T("Отмена") : names[t], ImVec2(118, 0))) { g_pick = !active; g_pickInd = !active; g_pickPark = false; g_drawTool = t; g_draft.clear(); g_brushCells.clear(); }
    }
    if (g_drawTool == 2 && g_pickInd && g_pick && !g_brushCells.empty()) { ImGui::SameLine(); if (ImGui::SmallButton(T("Готово"))) FinishBrush(); }
    ImGui::EndDisabled();
    bool re = false;
    ImGui::SetNextItemWidth(160); re |= ImGui::SliderFloat(T("отступ от улицы, м"), &g_indSetback, 6, 20, "%.0f");
    ImGui::SameLine(); ImGui::SetNextItemWidth(160); re |= ImGui::SliderFloat(T("зазор между зданиями, м"), &g_indGap, 3, 20, "%.0f");
    re |= ImGui::Checkbox(T("узлы сетей в зоне (подстанция, вода, канализация, тепло)"), &g_indNodes);
    re |= ImGui::Checkbox(T("конвейеры между заводами цепочки"), &g_indConv);
    re |= ImGui::Checkbox(T("остановки и пешеходные дорожки (тип остановки и пешая доступность — из настроек района)"), &g_indStops);
    ImGui::SameLine(); ImGui::TextDisabled("(?)"); ImGui::SetItemTooltip("%s", T("Узлы обслуживают заводы в радиусе. Подвести к ним линии от источников (трансформатор, водокачка, котельная) пока нужно самому или вкладкой «Сети» района."));
    if (re && g_indZone.ok && !ImGui::IsMouseDown(0)) GenIndustry();
    if (!g_indNote.empty()) ImGui::TextWrapped("%s", g_indNote.c_str());
    ImGui::BeginDisabled(!g_indZone.ok || g_indZone.items.empty() || eng::InstantBusy() || !eng::InstantSupported());
    if (ImGui::Button(T("Построить промзону"), ImVec2(220, 0))) IndBuild();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(T("Разложить заново"), ImVec2(160, 0)) && g_indZone.ok) GenIndustry();
    ImGui::SameLine();
    if (ImGui::Button(T("Сбросить##ind"), ImVec2(110, 0))) { g_indZone = IndZone(); g_indNote.clear(); }
}

// ===== the industry window and its toggle button (third button under the planner and parks buttons) =====
bool g_indOpen = false;
void IndPanel() {
    ImGui::SetNextWindowSize(ImVec2(640, 720), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(820, 110), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("##dp_industry", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 wp = ImGui::GetWindowPos(); float ww = ImGui::GetWindowWidth(); const float hh = 36;
    dl->AddRectFilled(wp, ImVec2(wp.x + ww, wp.y + hh), IM_COL32(150, 82, 36, 255), ImGui::GetStyle().WindowRounding, ImDrawFlags_RoundCornersTop);
    const char* title = T(":: Промышленность ::"); ImVec2 ts = ImGui::CalcTextSize(title);
    dl->AddText(ImVec2(wp.x + (ww - ts.x) / 2, wp.y + (hh - ts.y) / 2), IM_COL32(255, 250, 230, 255), title);
    ImGui::SetCursorPos(ImVec2(ww - 32, 6));
    if (ImGui::InvisibleButton("##iclose", ImVec2(24, 24))) g_indOpen = false;
    ImVec2 c(wp.x + ww - 20, wp.y + 18);
    dl->AddLine(ImVec2(c.x - 6, c.y - 6), ImVec2(c.x + 6, c.y + 6), IM_COL32(255, 240, 220, 230), 2.5f);
    dl->AddLine(ImVec2(c.x - 6, c.y + 6), ImVec2(c.x + 6, c.y - 6), IM_COL32(255, 240, 220, 230), 2.5f);
    ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().WindowPadding.x, hh + 8));
    ImGui::BeginChild("##indbody", ImVec2(0, 0));
    TabIndustry();
    ImGui::EndChild();
    ImGui::End();
}
void IndToggleButton(ImVec2 pos) {
    const float sz = 54;
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4, 4));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    ImGui::Begin("##dp_indtoggle", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove);
    ImVec2 p = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##itoggle", ImVec2(sz, sz))) g_indOpen = !g_indOpen;
    bool hov = ImGui::IsItemHovered();
    ImGui::SetItemTooltip(T("Промышленность: цепочки производства и промзона"));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 q(p.x + sz, p.y + sz);
    dl->AddRectFilled(ImVec2(p.x + 2, p.y + 3), ImVec2(q.x + 2, q.y + 3), IM_COL32(0, 0, 0, 70), 5);
    dl->AddRectFilled(p, q, g_indOpen ? IM_COL32(250, 236, 200, 255) : hov ? IM_COL32(246, 234, 206, 255) : IM_COL32(233, 222, 196, 255), 5);
    dl->AddRect(p, q, g_indOpen ? IM_COL32(150, 82, 36, 255) : IM_COL32(120, 92, 62, 255), 5, 0, g_indOpen ? 3.0f : 1.5f);
    // factory: chimney with smoke, sawtooth roof, windows
    const ImU32 wall = IM_COL32(120, 60, 40, 255), dark = IM_COL32(80, 50, 35, 255), win = IM_COL32(245, 215, 120, 255), smoke = IM_COL32(150, 150, 150, 200);
    dl->AddRectFilled(ImVec2(p.x + 36, p.y + 10), ImVec2(p.x + 42, p.y + 32), dark);                       // chimney
    dl->AddCircleFilled(ImVec2(p.x + 41, p.y + 8), 3.5f, smoke); dl->AddCircleFilled(ImVec2(p.x + 46, p.y + 5), 3, smoke);
    dl->AddRectFilled(ImVec2(p.x + 8, p.y + 30), ImVec2(p.x + 46, p.y + 46), wall);                        // hall
    for (int k = 0; k < 3; ++k) {                                                                           // sawtooth roof
        float x = p.x + 8 + k * 9.5f;
        dl->AddTriangleFilled(ImVec2(x, p.y + 30), ImVec2(x + 9.5f, p.y + 30), ImVec2(x + 9.5f, p.y + 21), wall);
    }
    for (int k = 0; k < 3; ++k) dl->AddRectFilled(ImVec2(p.x + 12 + k * 11.0f, p.y + 35), ImVec2(p.x + 18 + k * 11.0f, p.y + 41), win);
    dl->AddLine(ImVec2(p.x + 6, p.y + 47), ImVec2(q.x - 6, p.y + 47), IM_COL32(200, 180, 140, 255), 2.5f);
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

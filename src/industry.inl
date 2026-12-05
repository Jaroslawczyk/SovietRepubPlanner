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
    struct Engine { int type; V2 o; float ang; };   // conveyor engine: origin, plan angle of its model (any angle)
    std::vector<Engine> engines;
    int convMiss = 0;
    std::vector<Conv> convs;             // conveyors: output port of a producer -> input port of a consumer
    int linkMiss = 0;
    std::vector<PathSeg> roads;          // already cut into pieces
    std::vector<PathSeg> spurs;          // spur streets to corridor suppliers: built after the buildings
    bool access = false; PathSeg accessSeg{};   // street from a zone street end to the nearest end of a game road
    int wanted = 0, skipped = 0;
} g_indZone;
bool g_pickInd = false;
int  g_indRun = 0, g_indJobsB = 0, g_indJobsR = 0, g_indJobsD = 0;
float g_indSetback = 9, g_indGap = 6;
bool  g_indConv = true;               // conveyors with engines between the chain's buildings (rules: docs/internals.md)
int   g_indJobsC = 0, g_indOkC = 0, g_indJobsE = 0, g_indOkE = 0;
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
    if (g_indProduct < 0) for (size_t i = 0; i < prods.size(); ++i) if (prods[i] == "steel") g_indProduct = (int)i;
    if (g_indProduct < 0 || g_indProduct >= (int)prods.size()) return out;
    std::vector<ChainRow> rows;
    IndChain(prods[g_indProduct], g_indPerYear / 365.0f, 0, prods, rows);
    {   static int nl = 0; if (nl++ < 6) { std::string t; for (auto& r : rows) { char b[160]; snprintf(b, sizeof(b), " [%s %s x%.2f d%d %.2ft/d]", r.res.c_str(), r.type >= 0 ? catalog::All()[r.type].id.c_str() : "-", r.count, r.depth, r.perDay); t += b; } Log("industry chain rows:%s", t.c_str()); } }
    std::map<int, int> depthOf;
    for (auto& r : rows) if (r.type >= 0) { depthOf[r.type] = std::max(depthOf[r.type], r.depth); for (int k = 0; k < (int)ceilf(r.count - 0.01f) && out.size() < 60; ++k) out.push_back(r.type); }
    const auto& all = catalog::All();
    // Crops (user, 2026-11-29: "fields and wheat and everything they need"): the game grows plants on fields
    // (TYPE_FIELD, the workers stand there) worked by a farm's tractors (TYPE_FARM, no workers) - the chain found no
    // producer with workers and left plants to be brought in. Now: medium fields for the yearly amount (~450 t per
    // field a year - an estimate, the harvest formula is not read from the game yet) and a medium farm per 3 fields.
    for (auto& r : rows) {
        if (r.type >= 0 || r.res != "plants" || IndMode(r.res) == 2) continue;
        int field = -1, farm = -1;
        for (size_t i = 0; i < all.size(); ++i) { if (all[i].id == "field_medium") field = (int)i; if (all[i].id == "farm_medium") farm = (int)i; }
        if (field < 0 || farm < 0) continue;
        int nF = std::clamp((int)ceilf(r.perDay * 365.0f / 450.0f), 1, 12);
        for (int k = 0; k < (nF + 2) / 3; ++k) out.push_back(farm);
        for (int k = 0; k < nF; ++k) out.push_back(field);
        depthOf[farm] = depthOf[field] = r.depth;
        Log("industry: plants %.0f t a year -> %d fields, %d farms", r.perDay * 365.0f, nF, (nF + 2) / 3);
    }
    // logistics: a buffer warehouse for each product the player ticked (also for products brought in), one for the
    // final product, and a garage when any link goes by truck (a supplier without a belt output, or trucks picked)
    auto addId = [&](const char* id) { for (size_t i = 0; i < all.size(); ++i) if (all[i].id == id) { out.push_back((int)i); return; } };
    {   std::set<std::string> stored; bool trucks = false;
        for (auto& r : rows) {
            if (r.depth == 0) { if (g_indStoreFinal && stored.insert(r.res).second) { int s = IndStorageFor(r.res); if (s >= 0) out.push_back(s); } continue; }
            auto st = g_indStore.find(r.res);
            if (st != g_indStore.end() && st->second && stored.insert(r.res).second) { int s = IndStorageFor(r.res); if (s >= 0) out.push_back(s); }
            int m = IndMode(r.res);
            if (m == 1 || m == 3) trucks = true;
            if (m == 0 && r.type >= 0) { bool belt = false; for (auto& c : all[r.type].conns) belt |= c.kind == 13; trucks |= !belt; }
        }
        if (trucks && !out.empty()) addId("garage_small");
    }
    // the zone's own service nodes (they serve every building within their radius: power 250 m, water / sewage
    // 250 m, heat 380 m); one of each kind that any factory of the chain needs
    // Sized to the load (user, 2026-11-29: "the industrial zone has no transformers and nothing these buildings need"):
    // substations 2.5 MW each at most 90 % loaded, a transformer (19 MW, 6 outputs) feeding them by medium-voltage
    // wires (built with the zone), heat exchangers by their capacity, one water and one sewage node.
    if (g_indNodes && !out.empty()) {
        float P = 0, H = 0; bool water = false, sewage = false;
        for (int t : out) { P += all[t].powerLoad; H += all[t].heatLoad; water |= all[t].waterLoad > 0; sewage |= all[t].sewageLoad > 0; }
        auto find = [&](const char* id) { for (size_t i = 0; i < all.size(); ++i) if (all[i].id == id) return (int)i; return -1; };
        auto add = [&](const char* id, int n) { int t = find(id); for (int k = 0; t >= 0 && k < n; ++k) out.push_back(t); };
        int nSub = P > 0 ? std::max(1, (int)ceilf(P / 2.25f)) : 0;
        add("eletric_substation", nSub);
        if (nSub > 0) add("eletric_transformator", std::max((int)ceilf(P / 17.1f), (nSub + 5) / 6));
        if (water) add("water_substation", 1);
        if (sewage) add("sewage_substation", 1);
        if (H > 0) {
            int hs = find("heating_endstation_small"); float cap = hs >= 0 && all[hs].heatCap > 0 ? all[hs].heatCap : 1000.0f;
            add("heating_endstation_small", std::max(1, (int)ceilf(H / (cap * 0.9f))));
        }
        Log("industry nodes: power %.2f MW -> %d substations; heat %.0f", P, nSub, H);
    }
    // along the street in the order the goods flow: the deepest suppliers (mines) first, the final factory last, the
    // service nodes at the end; the same kind together
    // ... except the crop fields and their farms: they go after the factories (the user's chains, 2026-12-05: the
    // processing core together, joined by belts; 7 fields of 96 x 166 m filled the test zone first and the livestock
    // farm that needs them was left out)
    auto crop = [&](int t) { const auto& id = all[t].id; return id.rfind("field_", 0) == 0 || id.rfind("farm_", 0) == 0; };
    auto dep = [&](int t) { auto it = depthOf.find(t); float d = it == depthOf.end() ? -1.0f : (float)it->second; return crop(t) ? -2.0f : d; };   // (after the service nodes too)
    std::stable_sort(out.begin(), out.end(), [&](int x, int y) { return dep(x) != dep(y) ? dep(x) > dep(y) : x < y; });
    return out;
}

// rotation whose road connection points along (0, want) in v; returns -1 without a road connection
// Orientation of an industry building (user, 2026-11-28: "turn them any way, at any angle, and mirror them"):
// o & 3 = quarter turn (as ParkTurn), o & 4 = mirrored (the game's mirror flag G+0x11db0 negates the model z: placed
// in the game, a road exit at model z -44.7 came out at +44.7, the building is then "MIRRORZ_<type>"), o >> 3 = extra
// turn from kIndExtra. Collision boxes are the axis-aligned box round the turned building.
static const float kIndExtra[] = { 0.0f, 20.0f, -20.0f };
static const int kIndOrients = 4 * 2 * 3;
static float IndAngle(int o) { return (o & 3) * kPi / 2 + kIndExtra[(o >> 3) % 3] / 57.29578f; }
static bool IndMirror(int o) { return (o & 4) != 0; }
static V2 IndTurn(int o, float x, float z) {
    if (o & 4) z = -z;
    float a = IndAngle(o), c = cosf(a), s = sinf(a);
    return { x * c - z * s, x * s + z * c };
}
// The box of a building for the industry layout: the catalog box grown to take in all its connection points (+2 m) -
// an iron mine's conveyor output lay outside its catalog box and an engine 11 m from it was refused (code 4).
struct IndBoxT { float sx, sz, cx, cz; };
static IndBoxT IndBox(const BuildingType& t) {
    float x0 = t.cx - t.sx / 2, x1 = t.cx + t.sx / 2, z0 = t.cz - t.sz / 2, z1 = t.cz + t.sz / 2;
    for (auto& c : t.conns) if (c.kind >= 0 && fabsf(c.x) < 400 && fabsf(c.z) < 400) {
        x0 = std::min(x0, c.x - 2); x1 = std::max(x1, c.x + 2); z0 = std::min(z0, c.z - 2); z1 = std::max(z1, c.z + 2);
    }
    return { x1 - x0, z1 - z0, (x0 + x1) / 2, (z0 + z1) / 2 };
}
static void IndDims(const BuildingType& t, int o, float& w, float& d) {
    IndBoxT b = IndBox(t);
    float a = IndAngle(o), c = fabsf(cosf(a)), s = fabsf(sinf(a));
    w = b.sx * c + b.sz * s; d = b.sx * s + b.sz * c;
}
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

bool IndZoneCentre(V3& c) {
    if (!g_indZone.ok || g_indZone.a.pts.empty()) return false;
    c = { 0, 0, 0 };
    for (auto& p : g_indZone.a.pts) { c.x += p.x / g_indZone.a.pts.size(); c.z += p.z / g_indZone.a.pts.size(); }
    return true;
}
void GenIndustry() {
    IndZone& z = g_indZone; Area& a = z.a;
    z.items.clear(); z.roads.clear(); z.skipped = 0; z.access = false; z.convs.clear(); z.engines.clear(); z.convMiss = 0; z.spurs.clear(); z.stops.clear(); z.links.clear(); z.crosses.clear(); z.linkMiss = 0;
    const auto& all = catalog::All();
    if (GetFileAttributesW((GameDir() + L"DistrictPlanner.conv").c_str()) != INVALID_FILE_ATTRIBUTES) g_indConv = true;   // test switch
    std::vector<int> todo = IndChainBuildings();
    // a supplier joined by conveyor (it has a conveyor output and some building of the chain takes its product through a
    // conveyor input) is placed later around its consumer, ports facing; the rest goes into the street rows
    auto hasPort = [&](int t, int kind) { for (auto& c : all[t].conns) if (c.kind == kind) return true; return false; };
    auto convSupplier = [&](int t) {
        if (!g_indConv || !hasPort(t, 13)) return false;
        for (auto& pr : all[t].prod) if (IndMode(pr.first) == 1) return false;     // the player wants trucks for this link
        for (int c : todo) if (c != t && hasPort(c, 12)) for (auto& pr : all[t].prod) for (auto& cs : all[c].cons) if (pr.first == cs.first) return true;
        return false;
    };
    std::vector<int> suppliers;
    {   std::vector<int> rowsT;
        for (int t : todo) (convSupplier(t) ? suppliers : rowsT).push_back(t);
        todo.swap(rowsT);
    }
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
        for (size_t k = next; k < todo.size(); ++k) { const Conn* c = nullptr; int r = IndRot(all[todo[k]], 1, &c); float w0, d; IndDims(all[todo[k]], r < 0 ? 0 : r, w0, d); if (r < 0) d = all[todo[k]].sz; D = std::max(D, d); }
        float roadV = vStart + D + g_indSetback + kIndRoadHalf;
        // Planned layout (user, 2026-11-28): a chain with conveyor suppliers gets one street along the zone's south edge and
        // the whole zone north of it as one block - belts cannot cross a street, so a street through the middle halves it.
        const bool chainBlock = !suppliers.empty() && bandRoadV.empty();
        if (chainBlock) roadV = vStart + kIndRoadHalf;
        {   // the street position (up to 40 m further) with the longest run free of game lines
            float bestV = roadV, bestL = clearTo(roadV, crossU);
            for (float dv = 5; dv <= (chainBlock ? 20 : 40) && roadV + dv + kIndRoadHalf < a.maxV; dv += 5) { float l = clearTo(roadV + dv, crossU); if (l > bestL + 20) { bestL = l; bestV = roadV + dv; } }
            roadV = bestV;
        }
        if (roadV + kIndRoadHalf > a.maxV) break;
        const float uLimit = clearTo(roadV, crossU);
        float u[2] = { rowStart, rowStart };
        if (chainBlock) u[0] = u[1] = std::max(rowStart, (a.minU + a.maxU) / 2 - 50);   // the chain in the middle: suppliers fit on both sides
        float uWest = u[1];                                      // chain block: the west end of what is placed
        std::vector<float> cuts; float endU = rowStart;
        bool any = false;
        for (size_t k = next; k < todo.size();) {
            int t = todo[k];
            bool placed = false;
            int first = u[1] < u[0] ? 1 : 0;                         // the shorter row first: both sides of the street fill
            for (int si = 0; si < 2 && !placed; ++si) {
                int side = si ? 1 - first : first;                    // 0 = south row (faces +v), 1 = north row (faces -v)
                if (chainBlock && side == 0) continue;
                const Conn* c = nullptr;
                int rot = IndRot(all[t], side == 0 ? 1.0f : -1.0f, &c);
                if (rot < 0) { rot = side == 0 ? 0 : 2; c = nullptr; }
                float w, d; IndDims(all[t], rot, w, d);
                float frontV = side == 0 ? roadV - kIndRoadHalf - g_indSetback : roadV + kIndRoadHalf + g_indSetback;
                float cv = side == 0 ? frontV - d / 2 : frontV + d / 2;
                // east from the row's cursor; a chain block (the row starts in the middle of the zone) then also
                // westwards from its start, so warehouses and nodes that did not fit east are not dropped
                std::vector<float> spots;
                for (float cu = u[side] + w / 2; cu + w / 2 < uLimit; cu += 5) spots.push_back(cu);
                if (chainBlock && all[t].prod.empty() && all[t].cons.empty()) for (float cu = uWest - g_indGap - w / 2; cu - w / 2 > rowStart; cu -= 5) spots.push_back(cu);
                for (float cu : spots) {
                    if (side == 1 && roadV + kIndRoadHalf + g_indSetback + d > a.maxV) break;
                    if (!groundOk(cu - w / 2 - 2, cv - d / 2 - 2, cu + w / 2 + 2, cv + d / 2 + 2)) continue;
                    bool west = cu < uWest;
                    V2 off = IndTurn(rot, IndBox(all[t]).cx, IndBox(all[t]).cz);
                    IndItem it{ t, cu, cv, w, d, rot, cu - off.u, cv - off.v, cu, cv, roadV };
                    if (c) { V2 o = IndTurn(rot, c->x, c->z); it.cu = it.ou + o.u; it.cv = it.ov + o.v; }
                    z.items.push_back(it);
                    { V3 wp = LocalToWorld(a, it.ou, it.ov, 0); Log("industry zone: '%s' rot %d at %.0f %.0f, %.0f x %.0f m, row %s, front %.1f m from the street axis", all[t].id.c_str(), rot, wp.x, wp.z, w, d, side ? "north" : "south", fabsf(frontV - roadV)); }
                    cuts.push_back(it.cu);
                    if (west) uWest = cu - w / 2; else u[side] = cu + w / 2 + g_indGap;
                    endU = std::max(endU, cu + w / 2);
                    placed = true; any = true;
                    break;
                }
            }
            if (placed) { todo.erase(todo.begin() + k); continue; }
            ++k;                                                    // does not fit in this band: try the next building
        }
        if (any) { bandRoadV.push_back(roadV); cutsAt.push_back(cuts); bandEndU.push_back(endU); uLimitOf.push_back(uLimit + 4); }
        if (chainBlock && any) break;                               // one street only: the block north of it stays whole
        vStart = roadV + kIndRoadHalf + g_indSetback + D + 10;
        if (!any && next >= todo.size()) break;
    }
    z.skipped = (int)todo.size();
    const int rowsLeft = z.skipped;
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
    for (size_t b = 0; b < bandRoadV.size(); ++b) addCut(true, bandRoadV[b], crossU, suppliers.empty() ? std::min(bandEndU[b] + 25, uLimitOf[b]) : uLimitOf[b] - 4, cutsAt[b]);   // with conveyor suppliers: the whole free length, so they reach a street   // 25 m past the last building: the access street starts clear of the construction sites
    if (bandRoadV.size() > 1) {
        if (corridorClear(false, crossU, bandRoadV.front(), bandRoadV.back())) addCut(false, crossU, bandRoadV.front(), bandRoadV.back(), bandRoadV);
        else Log("industry zone: the cross street would cross a game line - the bands stay apart");
    }
    // Suppliers around their consumers (user, 2026-11-28: "not one next to the other in a row - placed and sorted by the
    // chain, joined by conveyors with engines"). Rules found in the game: a belt runs straight port -> port, within
    // ~40 deg of each port's axis ("Угол соединения слишком острый"), building to building ("Необходимо напрямую
    // соединить два здания"); an engine in between (producer output -> engine top input, engine output -> consumer
    // input). For every supplier: spots on a 10 m grid round a consumer that takes its product, 4 turns, free ground,
    // the road connection within 50 m of a zone street (the road check builds the driveway), and an engine spot that
    // makes both belts work; the shortest total wins.
    struct Port { V2 first; float second; V2 axis; };
    auto portsOf = [&](int type, int rot, float ou, float ov, int kind) {
        std::vector<Port> v;
        for (auto& c : all[type].conns) if (c.kind == kind) {
            V2 o = IndTurn(rot, c.x, c.z), ax = IndTurn(rot, c.dx, c.dz); float l = std::max(1e-3f, hypotf(ax.u, ax.v));
            v.push_back({ { ou + o.u, ov + o.v }, c.y, { ax.u / l, ax.v / l } });
        }
        return v;
    };
    int engType = -1; for (size_t t = 0; t < all.size(); ++t) if (all[t].id == "conveyor_engine") engType = (int)t;
    auto ang = [](V2 a, V2 b) { float la = hypotf(a.u, a.v), lb = hypotf(b.u, b.v); return acosf(std::clamp((a.u * b.u + a.v * b.v) / std::max(1e-4f, la * lb), -1.0f, 1.0f)) * 57.3f; };
    // kept-open input rays of placed suppliers still waiting for their own supplier: { consumer item, ray }
    std::vector<std::pair<int, PathSeg>> reserved;
    std::vector<PathSeg> predictedDrives;         // driveways the road check will build (building road connection -> street)
    auto boxFree = [&](float cu, float cv, float w, float d, float margin, int skip) {
        for (auto& rs : reserved) for (int q = 0; q <= 12; ++q) {
            float u = rs.second.u1 + (rs.second.u2 - rs.second.u1) * q / 12, v = rs.second.v1 + (rs.second.v2 - rs.second.v1) * q / 12;
            if (fabsf(u - cu) < w / 2 + 4 && fabsf(v - cv) < d / 2 + 4) return false;
        }
        if (!groundOk(cu - w / 2 - 2, cv - d / 2 - 2, cu + w / 2 + 2, cv + d / 2 + 2)) return false;
        for (size_t k = 0; k < z.items.size(); ++k) { if ((int)k == skip) continue; const IndItem& o = z.items[k]; if (fabsf(cu - o.u) < (w + o.w) / 2 + margin && fabsf(cv - o.v) < (d + o.d) / 2 + margin) return false; }
        for (auto& e : z.engines) if (fabsf(cu - e.o.u) < w / 2 + 9 && fabsf(cv - e.o.v) < d / 2 + 9) return false;
        for (auto& rd : z.spurs) for (int q = 0; q <= 10; ++q) {
            float u = rd.u1 + (rd.u2 - rd.u1) * q / 10, v = rd.v1 + (rd.v2 - rd.v1) * q / 10;
            if (fabsf(u - cu) < w / 2 + kIndRoadHalf + 3 && fabsf(v - cv) < d / 2 + kIndRoadHalf + 3) return false;
        }
        for (auto& rd : z.roads) for (int q = 0; q <= 10; ++q) {
            float u = rd.u1 + (rd.u2 - rd.u1) * q / 10, v = rd.v1 + (rd.v2 - rd.v1) * q / 10;
            if (fabsf(u - cu) < w / 2 + kIndRoadHalf + 3 && fabsf(v - cv) < d / 2 + kIndRoadHalf + 3) return false;
        }
        // nor on a belt already planned (an engine set on another chain's belt: code 1)
        for (auto& b : z.convs) { float L = hypotf(b.b.u - b.a.u, b.b.v - b.a.v); int n = std::max(2, (int)(L / 3));
            for (int q = 1; q < n; ++q) { float u = b.a.u + (b.b.u - b.a.u) * q / n, v = b.a.v + (b.b.v - b.a.v) * q / n;
                if (fabsf(u - cu) < w / 2 + 3 && fabsf(v - cv) < d / 2 + 3) return false; } }
        // nor on a planned driveway (test 2026-11-28: a conveyor engine 13 m from a driveway was refused, code 1)
        for (auto& dv : predictedDrives) { float L = hypotf(dv.u2 - dv.u1, dv.v2 - dv.v1); int n = std::max(2, (int)(L / 3));
            for (int q = 0; q <= n; ++q) { float u = dv.u1 + (dv.u2 - dv.u1) * q / n, v = dv.v1 + (dv.v2 - dv.v1) * q / n;
                if (fabsf(u - cu) < w / 2 + margin + 4 && fabsf(v - cv) < d / 2 + margin + 4) return false; } }
        return true;
    };
    auto segsCross = [](V2 p, V2 q, V2 r, V2 t) {
        auto cr = [](V2 a, V2 b, V2 c) { return (b.u - a.u) * (c.v - a.v) - (b.v - a.v) * (c.u - a.u); };
        float d1 = cr(p, q, r), d2 = cr(p, q, t), d3 = cr(r, t, p), d4 = cr(r, t, q);
        return ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0)) && fabsf(d1) > 1e-3f && fabsf(d2) > 1e-3f && fabsf(d3) > 1e-3f && fabsf(d4) > 1e-3f;
    };
    auto clearSeg = [&](V2 a, V2 b, int skipA, int skipB, V2 extraC, float extraW, float extraD) {
        float L = hypotf(b.u - a.u, b.v - a.v);
        for (auto& cv2 : z.convs) if (segsCross(a, b, cv2.a, cv2.b)) return false;      // belts do not cross belts
        for (auto& rs : reserved) if (segsCross(a, b, V2{ rs.second.u1, rs.second.v1 }, V2{ rs.second.u2, rs.second.v2 })) return false;   // nor a kept-open input corridor
        for (auto& dv : predictedDrives) if (segsCross(a, b, V2{ dv.u1, dv.v1 }, V2{ dv.u2, dv.v2 })) return false;
        for (float t = 4; t < L - 4; t += 3) {
            float u = a.u + (b.u - a.u) * t / L, v = a.v + (b.v - a.v) * t / L;
            for (size_t k = 0; k < z.items.size(); ++k) { if ((int)k == skipA || (int)k == skipB) continue; const IndItem& o = z.items[k]; if (fabsf(u - o.u) < o.w / 2 + 1 && fabsf(v - o.v) < o.d / 2 + 1) return false; }
            if (extraW > 0 && fabsf(u - extraC.u) < extraW / 2 + 1 && fabsf(v - extraC.v) < extraD / 2 + 1) return false;
            for (auto& e : z.engines) if (hypotf(u - e.o.u, v - e.o.v) < 11) return false;
            for (auto& rd : z.roads) if (SegDist(rd, u, v) < kIndRoadHalf + 3) return false;   // "Мешает другая инфраструктура"
            for (auto& rd : z.spurs) if (SegDist(rd, u, v) < kIndRoadHalf + 3) return false;
            for (auto& dv : predictedDrives) if (SegDist(dv, u, v) < 4) return false;          // nor a driveway
        }
        return true;
    };
    auto clearWhy = [&](V2 a, V2 b, int skipA, int skipB, V2 extraC, float extraW, float extraD) -> std::string {
        float L = hypotf(b.u - a.u, b.v - a.v); char t2[96];
        for (auto& cv2 : z.convs) if (segsCross(a, b, cv2.a, cv2.b)) return "crosses a belt";
        for (auto& dv : predictedDrives) if (segsCross(a, b, V2{ dv.u1, dv.v1 }, V2{ dv.u2, dv.v2 })) return "crosses a driveway";
        for (float t = 4; t < L - 4; t += 3) {
            float u = a.u + (b.u - a.u) * t / L, v = a.v + (b.v - a.v) * t / L;
            for (size_t k = 0; k < z.items.size(); ++k) { if ((int)k == skipA || (int)k == skipB) continue; const IndItem& o = z.items[k]; if (fabsf(u - o.u) < o.w / 2 + 1 && fabsf(v - o.v) < o.d / 2 + 1) { snprintf(t2, sizeof(t2), "through '%s' at %.0f m", all[o.type].id.c_str(), t); return t2; } }
            if (extraW > 0 && fabsf(u - extraC.u) < extraW / 2 + 1 && fabsf(v - extraC.v) < extraD / 2 + 1) { snprintf(t2, sizeof(t2), "through the supplier itself at %.0f m", t); return t2; }
            for (auto& e : z.engines) if (hypotf(u - e.o.u, v - e.o.v) < 8) return "near an engine";
            for (auto& rd : z.roads) if (SegDist(rd, u, v) < kIndRoadHalf + 3) { snprintf(t2, sizeof(t2), "street at %.0f m", t); return t2; }
            for (auto& rd : z.spurs) if (SegDist(rd, u, v) < kIndRoadHalf + 3) return "spur";
            for (auto& dv : predictedDrives) if (SegDist(dv, u, v) < 4) return "along a driveway";
        }
        return "path engines";
    };
    auto addDrive = [&](const IndItem& it) {
        if (!IndNeedsDrive(all[it.type])) return;
        for (auto& cn : all[it.type].conns) if (cn.kind == 1) {
            V2 o = IndTurn(it.rot, cn.x, cn.z); V2 P{ it.ou + o.u, it.ov + o.v };
            float bd = 1e9f; V2 Q{};
            for (auto& rd : z.roads) { float qu, qv, d = SegDist(rd, P.u, P.v, &qu, &qv); if (d < bd) { bd = d; Q = { qu, qv }; } }
            if (bd < 80) predictedDrives.push_back({ P.u, P.v, Q.u, Q.v });
            break;
        }
    };
    for (auto& it : z.items) addDrive(it);
    auto driveOk = [&](int type, int rot, float ou, float ov) {   // its future driveway crosses no belt and no engine
        if (!IndNeedsDrive(all[type])) return true;
        for (auto& cn : all[type].conns) if (cn.kind == 1) {
            V2 o = IndTurn(rot, cn.x, cn.z); V2 P{ ou + o.u, ov + o.v };
            float bd = 1e9f; V2 Q{};
            for (auto& rd : z.roads) { float qu, qv, d = SegDist(rd, P.u, P.v, &qu, &qv); if (d < bd) { bd = d; Q = { qu, qv }; } }
            for (auto& cv2 : z.convs) if (segsCross(P, Q, cv2.a, cv2.b)) return false;
            for (auto& e : z.engines) if (SegDist(PathSeg{ P.u, P.v, Q.u, Q.v }, e.o.u, e.o.v) < 9) return false;
            return true;
        }
        return true;
    };
    struct EngFit { float len = 1e9f; IndZone::Engine e{}; V2 in{}, out{}; float inH = 0, outH = 0; };
    // the engine between output port P (axis pAx) and input port C (axis cAx); skipP / skipC: the two buildings
    auto findEngine = [&](const Port& Pp, const Port& Cp, int skipP, int skipC, V2 extraC, float extraW, float extraD) {
        EngFit best;
        if (engType < 0) return best;
        const BuildingType& et = all[engType];
        const Conn* ci = nullptr; std::vector<const Conn*> cos;
        for (auto& c : et.conns) { if (c.kind == 12 && !ci) ci = &c; if (c.kind == 13) cos.push_back(&c); }
        if (!ci) return best;
        V2 P = Pp.first, C = Cp.first;
        float baseA = atan2f(Pp.axis.v, Pp.axis.u);
        float minL1 = std::max(12.0f, (ci->y - Pp.second) / 0.6f);   // the climb to the engine's top input: a 17 m rise over 30 m worked
        for (float da = -35; da <= 35.01f; da += 7) for (float L1 = minL1; L1 <= minL1 + 50; L1 += 6) {
            float a = baseA + da / 57.3f; V2 d{ cosf(a), sinf(a) };
            V2 Ein{ P.u + d.u * L1, P.v + d.v * L1 };
            float phi = atan2f(-d.u, d.v);
            V2 O{ Ein.u - (ci->x * cosf(phi) - ci->z * sinf(phi)), Ein.v - (ci->x * sinf(phi) + ci->z * cosf(phi)) };
            if (!boxFree(O.u, O.v, 12, 12, 4, -1)) continue;
            if (extraW > 0 && fabsf(O.u - extraC.u) < extraW / 2 + 8 && fabsf(O.v - extraC.v) < extraD / 2 + 8) continue;
            if (!clearSeg(P, Ein, skipP, -1, extraC, skipP < 0 ? 0 : extraW, extraD)) continue;
            for (const Conn* co : cos) {
                V2 oAx{ co->dx * cosf(phi) - co->dz * sinf(phi), co->dx * sinf(phi) + co->dz * cosf(phi) };
                V2 Eo{ O.u + co->x * cosf(phi) - co->z * sinf(phi), O.v + co->x * sinf(phi) + co->z * cosf(phi) };
                V2 v{ C.u - Eo.u, C.v - Eo.v }; float L2 = hypotf(v.u, v.v);
                if (L2 < 10 || L2 > 140) continue;
                if (ang(v, oAx) > 35 || ang(V2{ -v.u, -v.v }, Cp.axis) > 35) continue;
                if (!clearSeg(Eo, C, -1, skipC, extraC, skipC < 0 ? 0 : extraW, extraD)) continue;
                if (L1 + L2 < best.len) { best.len = L1 + L2; best.e = { engType, O, phi }; best.in = Ein; best.out = Eo; best.inH = ci->y; best.outH = co->y; }
            }
        }
        return best;
    };
    // Engine chains (user, 2026-11-28): when no single engine joins the ports, a second engine turns the belt - an engine's
    // side outputs leave at 90 deg, so a belt can go round a building: output -> engine 1 -> engine 2 -> input.
    struct EngOpt { IndZone::Engine e; V2 in; float inH, len; Port outs[3]; int nOuts; };
    struct Chain { float len = 1e9f; std::vector<IndZone::Engine> engines; std::vector<IndZone::Conv> belts; };
    auto engineOptions = [&](const Port& P, V2 avoid, float avoidR, V2 extraC, float extraW, float extraD, int skipSrc) {
        std::vector<EngOpt> v;
        if (engType < 0) return v;
        const BuildingType& et = all[engType];
        const Conn* ci = nullptr; std::vector<const Conn*> cos;
        for (auto& c : et.conns) { if (c.kind == 12 && !ci) ci = &c; if (c.kind == 13) cos.push_back(&c); }
        if (!ci) return v;
        float baseA = atan2f(P.axis.v, P.axis.u), minL = std::max(12.0f, (ci->y - P.second) / 0.6f);
        for (float da = -30; da <= 30.01f; da += 10) for (float L = minL; L <= minL + 40; L += 8) {
            float a2 = baseA + da / 57.3f; V2 d{ cosf(a2), sinf(a2) };
            V2 Ein{ P.first.u + d.u * L, P.first.v + d.v * L };
            float phi = atan2f(-d.u, d.v);
            V2 O{ Ein.u - (ci->x * cosf(phi) - ci->z * sinf(phi)), Ein.v - (ci->x * sinf(phi) + ci->z * cosf(phi)) };
            if (!boxFree(O.u, O.v, 12, 12, 4, -1)) continue;
            if (avoidR > 0 && hypotf(O.u - avoid.u, O.v - avoid.v) < avoidR) continue;
            if (extraW > 0 && fabsf(O.u - extraC.u) < extraW / 2 + 8 && fabsf(O.v - extraC.v) < extraD / 2 + 8) continue;
            if (!clearSeg(P.first, Ein, skipSrc, -1, extraC, skipSrc < 0 ? 0 : extraW, extraD)) continue;
            if (avoidR > 0) { bool hit = false; for (int q = 1; q < 10; ++q) { float u = P.first.u + (Ein.u - P.first.u) * q / 10, w2 = P.first.v + (Ein.v - P.first.v) * q / 10; if (hypotf(u - avoid.u, w2 - avoid.v) < 8 && q > 2) hit = true; } if (hit) continue; }
            EngOpt o{ { engType, O, phi }, Ein, ci->y, L, {}, 0 };
            for (const Conn* co : cos) if (o.nOuts < 3) {
                V2 oAx{ co->dx * cosf(phi) - co->dz * sinf(phi), co->dx * sinf(phi) + co->dz * cosf(phi) };
                float al = std::max(1e-3f, hypotf(oAx.u, oAx.v));
                o.outs[o.nOuts++] = { { O.u + co->x * cosf(phi) - co->z * sinf(phi), O.v + co->x * sinf(phi) + co->z * cosf(phi) }, co->y, { oAx.u / al, oAx.v / al } };
            }
            v.push_back(o);
        }
        return v;
    };
    auto direct = [&](const Port& from, const Port& C, int skipC, V2 extraC, float extraW, float extraD, V2 avoid, float avoidR) {
        V2 v{ C.first.u - from.first.u, C.first.v - from.first.v }; float L = hypotf(v.u, v.v);
        if (L < 10 || L > 140) return -1.0f;
        if (ang(v, from.axis) > 35 || ang(V2{ -v.u, -v.v }, C.axis) > 35) return -1.0f;
        if (!clearSeg(from.first, C.first, -1, skipC, extraC, skipC < 0 ? 0 : extraW, extraD)) return -1.0f;
        if (avoidR > 0) for (int q = 1; q < 10; ++q) { float u = from.first.u + v.u * q / 10, w2 = from.first.v + v.v * q / 10; if (q > 2 && hypotf(u - avoid.u, w2 - avoid.v) < 8) return -1.0f; }
        return L;
    };
    auto findChain2 = [&](const Port& Pp, const Port& Cp, int skipC, V2 extraC, float extraW, float extraD) {
        Chain best;
        auto o1s = engineOptions(Pp, {}, 0, extraC, extraW, extraD, -1);
        // the first engines whose outputs get nearest the input first
        std::sort(o1s.begin(), o1s.end(), [&](const EngOpt& x, const EngOpt& y) {
            auto dmin = [&](const EngOpt& o) { float d = 1e9f; for (int k = 0; k < o.nOuts; ++k) d = std::min(d, hypotf(o.outs[k].first.u - Cp.first.u, o.outs[k].first.v - Cp.first.v)); return d; };
            return dmin(x) < dmin(y); });
        if (o1s.size() > 12) o1s.resize(12);
        for (auto& o1 : o1s) for (int k1 = 0; k1 < o1.nOuts; ++k1) {
            auto o2s = engineOptions(o1.outs[k1], o1.e.o, 16, extraC, extraW, extraD, -1);
            for (auto& o2 : o2s) for (int k2 = 0; k2 < o2.nOuts; ++k2) {
                float L3 = direct(o2.outs[k2], Cp, skipC, extraC, extraW, extraD, o1.e.o, 10);
                if (L3 < 0) continue;
                float tot = o1.len + o2.len + L3;
                if (tot < best.len) {
                    best.len = tot; best.engines = { o1.e, o2.e };
                    best.belts = { { Pp.first, o1.in, Pp.second, o1.inH, "" }, { o1.outs[k1].first, o2.in, o1.outs[k1].second, o2.inH, "" }, { o2.outs[k2].first, Cp.first, o2.outs[k2].second, Cp.second, "" } };
                }
            }
        }
        return best;
    };
    // Best-first search for a belt route with up to 3 engines (user, 2026-11-28: "suppliers at the side and behind, the
    // belt along the wall through 2-3 engines"). A state is an output port (position, axis, height); a step puts an engine
    // whose top input faces that port (within 30 deg of the port's axis, a climb of at most 0.6) and goes on from one of
    // its three ground outputs; the goal is an output that reaches the input port directly (35 deg at both ports). The
    // cheapest-first queue is ordered by belt so far + distance left; at most 260 states are opened per search.
    struct RNode { Port out; float g; int parent; IndZone::Engine e; V2 in; float inH; int depth; };
    long rsc[8] = {}; float nearMiss[6] = { 1e9f }; std::string nearWhy;   // route search rejects: 0 engine near path, 1 engine site, 2 engine in supplier, 3 first leg, 4 direct length, 5 direct angle, 6 direct blocked, 7 engines tried
    auto routeSearch = [&](const Port& Pp, const Port& Cp, int skipC, V2 extraC, float extraW, float extraD) {
        Chain best;
        if (engType < 0) return best;
        const BuildingType& et = all[engType];
        const Conn* ci = nullptr; std::vector<const Conn*> cos;
        for (auto& c : et.conns) { if (c.kind == 12 && !ci) ci = &c; if (c.kind == 13) cos.push_back(&c); }
        if (!ci) return best;
        std::vector<RNode> nodes; nodes.push_back({ Pp, 0, -1, {}, {}, 0, 0 });
        auto h = [&](const Port& o) { return hypotf(Cp.first.u - o.first.u, Cp.first.v - o.first.v); };
        std::vector<std::pair<float, int>> open{ { h(Pp), 0 } };
        auto pathEngines = [&](int n) { std::vector<V2> v; for (int k = n; k >= 0 && nodes[k].parent >= 0; k = nodes[k].parent) v.push_back(nodes[k].e.o); return v; };
        auto nearAny = [](const std::vector<V2>& v, V2 p, float r) { for (auto& q : v) if (hypotf(q.u - p.u, q.v - p.v) < r) return true; return false; };
        auto segAvoids = [&](V2 a, V2 b, const std::vector<V2>& avoid) {
            float L = hypotf(b.u - a.u, b.v - a.v);
            for (float t = 6; t < L - 6; t += 3) { V2 p{ a.u + (b.u - a.u) * t / L, a.v + (b.v - a.v) * t / L }; if (nearAny(avoid, p, 8)) return false; }
            return true;
        };
        int opened = 0;
        while (!open.empty() && opened < 260) {
            auto itMin = std::min_element(open.begin(), open.end());
            int n = itMin->second; open.erase(itMin); ++opened;
            const RNode node = nodes[n];
            if (node.g + h(node.out) >= best.len) continue;
            auto avoid = pathEngines(n);
            // direct to the input?
            if (n != 0 || true) {
                V2 v{ Cp.first.u - node.out.first.u, Cp.first.v - node.out.first.v }; float L = hypotf(v.u, v.v);
                bool lenOk = L >= 10 && L <= 130, angOk = ang(v, node.out.axis) <= 35 && ang(V2{ -v.u, -v.v }, Cp.axis) <= 35;
                bool clr = lenOk && angOk && n != 0 && clearSeg(node.out.first, Cp.first, -1, skipC, extraC, skipC < 0 ? 0 : extraW, extraD) && segAvoids(node.out.first, Cp.first, avoid);
                if (n != 0) { if (!lenOk) ++rsc[4]; else if (!angOk) ++rsc[5]; else if (!clr) ++rsc[6];
                    float a1 = ang(v, node.out.axis), a2 = ang(V2{ -v.u, -v.v }, Cp.axis);
                    if (lenOk && std::max(a1, a2) < nearMiss[0]) { nearWhy = clearWhy(node.out.first, Cp.first, -1, skipC, extraC, skipC < 0 ? 0 : extraW, extraD); nearMiss[0] = std::max(a1, a2); nearMiss[1] = a1; nearMiss[2] = a2; nearMiss[3] = L; nearMiss[4] = Cp.second; nearMiss[5] = node.out.second; } }
                if (clr) {
                    float tot = node.g + L;
                    if (tot < best.len) {
                        best = Chain(); best.len = tot;
                        std::vector<int> path; for (int k = n; k >= 0; k = nodes[k].parent) path.push_back(k);
                        std::reverse(path.begin(), path.end());
                        for (size_t q = 1; q < path.size(); ++q) {
                            const RNode& pr = nodes[path[q - 1]]; const RNode& cu = nodes[path[q]];
                            best.engines.push_back(cu.e);
                            best.belts.push_back({ pr.out.first, cu.in, pr.out.second, cu.inH, "" });
                        }
                        best.belts.push_back({ node.out.first, Cp.first, node.out.second, Cp.second, "" });
                    }
                }
            }
            if (node.depth >= 3) continue;
            float baseA = atan2f(node.out.axis.v, node.out.axis.u), minL = std::max(12.0f, (ci->y - node.out.second) / 0.6f);
            for (float da = -30; da <= 30.01f; da += 15) for (float L = minL; L <= minL + 30; L += 15) {
                float a2 = baseA + da / 57.3f; V2 d{ cosf(a2), sinf(a2) };
                V2 Ein{ node.out.first.u + d.u * L, node.out.first.v + d.v * L };
                float phi = atan2f(-d.u, d.v);
                V2 O{ Ein.u - (ci->x * cosf(phi) - ci->z * sinf(phi)), Ein.v - (ci->x * sinf(phi) + ci->z * cosf(phi)) };
                if (nearAny(avoid, O, 16)) { ++rsc[0]; continue; }
                if (!boxFree(O.u, O.v, 12, 12, 10, -1)) { ++rsc[1]; continue; }   // a building's site is wider than its box (code 4 at 4 m)
                if (extraW > 0 && fabsf(O.u - extraC.u) < extraW / 2 + 16 && fabsf(O.v - extraC.v) < extraD / 2 + 16) { ++rsc[2]; continue; }   // 10 m: code 4 next to an iron mine
                if (!clearSeg(node.out.first, Ein, -1, -1, extraC, n == 0 ? 0 : extraW, extraD) || !segAvoids(node.out.first, Ein, avoid)) { ++rsc[3]; continue; }
                ++rsc[7];
                for (const Conn* co : cos) {
                    V2 oAx{ co->dx * cosf(phi) - co->dz * sinf(phi), co->dx * sinf(phi) + co->dz * cosf(phi) };
                    float al = std::max(1e-3f, hypotf(oAx.u, oAx.v));
                    Port o{ { O.u + co->x * cosf(phi) - co->z * sinf(phi), O.v + co->x * sinf(phi) + co->z * cosf(phi) }, co->y, { oAx.u / al, oAx.v / al } };
                    nodes.push_back({ o, node.g + L, n, { engType, O, phi }, Ein, ci->y, node.depth + 1 });
                    open.push_back({ node.g + L + h(o) + 20, (int)nodes.size() - 1 });
                }
            }
        }
        return best;
    };

    // its own driveway against its own belts and engines (driveOk only sees what is already placed)
    auto ownDriveClear = [&](int type, int rot, float ou, float ov, const std::vector<IndZone::Conv>& belts, const std::vector<IndZone::Engine>& engs) {
        if (!IndNeedsDrive(all[type])) return true;
        for (auto& cn : all[type].conns) if (cn.kind == 1) {
            V2 o = IndTurn(rot, cn.x, cn.z); V2 P{ ou + o.u, ov + o.v };
            float bd = 1e9f; V2 Q{};
            for (auto& rd : z.roads) { float qu, qv, d = SegDist(rd, P.u, P.v, &qu, &qv); if (d < bd) { bd = d; Q = { qu, qv }; } }
            for (auto& b : belts) { if (segsCross(P, Q, b.a, b.b)) return false; if (SegDist(PathSeg{ b.a.u, b.a.v, b.b.u, b.b.v }, P.u, P.v) < 6) return false; }
            for (auto& e : engs) if (SegDist(PathSeg{ P.u, P.v, Q.u, Q.v }, e.o.u, e.o.v) < 10) return false;
            break;
        }
        return true;
    };
    // a spur street from the nearest zone street to a supplier's road exit (70..200 m away): it must not cross a belt
    // (placed or planned), a building or an engine; laid by cutting the street where it leaves
    auto spurCheck = [&](int type, int rot, float ou, float ov, const std::vector<IndZone::Conv>& belts, const std::vector<IndZone::Engine>& engs,
                         V2 cu, float w, float d, PathSeg& out) {
        V2 R{}; bool has = false;
        for (auto& cn : all[type].conns) if (cn.kind == 1) { V2 o = IndTurn(rot, cn.x, cn.z); R = { ou + o.u, ov + o.v }; has = true; break; }
        if (!has) return false;
        // where it may leave: the nearest point of every street / spur piece and points every 10 m along them, nearest
        // first - the nearest point alone often lay behind a building (test 2026-11-28)
        std::vector<std::pair<float, V2>> starts;
        auto addPiece = [&](const PathSeg& rd) {
            float qu, qv, dd = SegDist(rd, R.u, R.v, &qu, &qv); starts.push_back({ dd, { qu, qv } });
            float L = hypotf(rd.u2 - rd.u1, rd.v2 - rd.v1);
            for (float t = 5; t < L - 5; t += 10) { V2 q{ rd.u1 + (rd.u2 - rd.u1) * t / L, rd.v1 + (rd.v2 - rd.v1) * t / L }; starts.push_back({ hypotf(q.u - R.u, q.v - R.v), q }); }
        };
        for (auto& rd : z.roads) addPiece(rd);
        for (auto& rd : z.spurs) addPiece(rd);
        std::sort(starts.begin(), starts.end(), [](const std::pair<float, V2>& x, const std::pair<float, V2>& y) { return x.first < y.first; });
        int tried = 0;
        for (auto& st2 : starts) {
            if (st2.first > 260 || tried >= 16) break;
            if (st2.first < 15) continue;
            ++tried;
            V2 S = st2.second; float bd2 = st2.first; bool ok = true;
            for (auto& cv2 : z.convs) if (segsCross(S, R, cv2.a, cv2.b)) ok = false;
            for (auto& b : belts) if (segsCross(S, R, b.a, b.b)) ok = false;
            for (auto& sp : z.spurs) if (ok && SegDist(sp, S.u, S.v) > 0.5f && segsCross(S, R, V2{ sp.u1, sp.v1 }, V2{ sp.u2, sp.v2 })) ok = false;
            for (auto& rs : reserved) if (ok && segsCross(S, R, V2{ rs.second.u1, rs.second.v1 }, V2{ rs.second.u2, rs.second.v2 })) ok = false;
            for (float t = 4; t < bd2 - 6 && ok; t += 3) {
                float u = S.u + (R.u - S.u) * t / bd2, v = S.v + (R.v - S.v) * t / bd2;
                for (auto& it : z.items) if (fabsf(u - it.u) < it.w / 2 + 3 && fabsf(v - it.v) < it.d / 2 + 3) ok = false;
                if (fabsf(u - cu.u) < w / 2 && fabsf(v - cu.v) < d / 2) ok = false;
                for (auto& e : z.engines) if (hypotf(u - e.o.u, v - e.o.v) < 16) ok = false;   // 13 m: the engine was refused (code 1)
                for (auto& e : engs) if (hypotf(u - e.o.u, v - e.o.v) < 16) ok = false;
                for (auto& b : z.convs) if (SegDist(PathSeg{ b.a.u, b.a.v, b.b.u, b.b.v }, u, v) < kIndRoadHalf + 3) ok = false;   // nor touching a belt
                for (auto& b : belts) if (SegDist(PathSeg{ b.a.u, b.a.v, b.b.u, b.b.v }, u, v) < kIndRoadHalf + 3) ok = false;
                for (auto& pd : predictedDrives) if (SegDist(pd, u, v) < 4) ok = false;
                for (auto& rd : z.roads) if (t > 12 && SegDist(rd, u, v) < kIndRoadHalf + 2) ok = false;   // not along another street
            }
            if (!ok) continue;
            out = { S.u, S.v, R.u, R.v };
            return true;
        }
        return false;
    };
    auto laySpur = [&](PathSeg sp, const char* who) {
        V2 S{ sp.u1, sp.v1 }; std::vector<PathSeg> cut;
        for (auto& rd : z.roads) {
            if (SegDist(rd, S.u, S.v) > 0.5f) { cut.push_back(rd); continue; }
            float la = hypotf(S.u - rd.u1, S.v - rd.v1), lb = hypotf(rd.u2 - S.u, rd.v2 - S.v);
            if (la < 10) { S = { rd.u1, rd.v1 }; cut.push_back(rd); continue; }
            if (lb < 10) { S = { rd.u2, rd.v2 }; cut.push_back(rd); continue; }
            cut.push_back({ rd.u1, rd.v1, S.u, S.v }); cut.push_back({ S.u, S.v, rd.u2, rd.v2 });
        }
        z.roads.swap(cut);
        {   std::vector<PathSeg> cut2;                      // leaves the middle of a spur: that spur is cut there as well
            for (auto& rd : z.spurs) {
                if (SegDist(rd, S.u, S.v) > 0.5f) { cut2.push_back(rd); continue; }
                float la = hypotf(S.u - rd.u1, S.v - rd.v1), lb = hypotf(rd.u2 - S.u, rd.v2 - S.v);
                if (la < 10) { S = { rd.u1, rd.v1 }; cut2.push_back(rd); continue; }
                if (lb < 10) { S = { rd.u2, rd.v2 }; cut2.push_back(rd); continue; }
                cut2.push_back({ rd.u1, rd.v1, S.u, S.v }); cut2.push_back({ S.u, S.v, rd.u2, rd.v2 });
            }
            z.spurs.swap(cut2);
        }
        z.spurs.push_back({ S.u, S.v, sp.u2, sp.v2 });
        Log("industry zone: spur street %.0f m to '%s'", hypotf(sp.u2 - S.u, sp.v2 - S.v), who);
    };
    // A supplier that is fed by another supplier (coal processing <- coal mine) keeps its own conveyor inputs open:
    // the inputs whose ray (10..110 m along the port axis) stays on free zone ground - no building, street, belt or
    // engine on it. User, 2026-11-28: the mine got no spot because the processing plant's inputs faced the street.
    auto needsFeed = [&](int type) {
        for (int o : suppliers) if (o != type) for (auto& pr : all[o].prod) for (auto& cs : all[type].cons) if (pr.first == cs.first) return true;
        return false;
    };
    auto inputsOpen = [&](int type, int rot, float ou, float ov, V2 cu, float w, float d) {
        int open = 0;
        for (auto& c : all[type].conns) if (c.kind == 12) {
            V2 o = IndTurn(rot, c.x, c.z), ax = IndTurn(rot, c.dx, c.dz); float l = std::max(1e-3f, hypotf(ax.u, ax.v)); ax = { ax.u / l, ax.v / l };
            V2 P{ ou + o.u, ov + o.v }; bool ok = true;
            for (float t = 10; t <= 110 && ok; t += 5) {
                V2 q{ P.u + ax.u * t, P.v + ax.v * t };
                if (!groundOk(q.u - 2, q.v - 2, q.u + 2, q.v + 2)) ok = false;
                if (fabsf(q.u - cu.u) < w / 2 && fabsf(q.v - cu.v) < d / 2) ok = false;
                for (auto& it : z.items) if (fabsf(q.u - it.u) < it.w / 2 + 2 && fabsf(q.v - it.v) < it.d / 2 + 2) ok = false;
                for (auto& rd : z.roads) if (SegDist(rd, q.u, q.v) < kIndRoadHalf + 3) ok = false;
                for (auto& e : z.engines) if (hypotf(q.u - e.o.u, q.v - e.o.v) < 8) ok = false;
            }
            V2 E{ P.u + ax.u * 110, P.v + ax.v * 110 };
            for (auto& cv2 : z.convs) if (segsCross(P, E, cv2.a, cv2.b)) ok = false;
            if (ok) ++open;
        }
        return open;
    };
    auto reserveInputs = [&](int item) {
        const IndItem& it = z.items[item];
        if (!needsFeed(it.type)) return;
        int n = 0;
        for (auto& c : all[it.type].conns) if (c.kind == 12 && n < 2) {
            V2 o = IndTurn(it.rot, c.x, c.z), ax = IndTurn(it.rot, c.dx, c.dz); float l = std::max(1e-3f, hypotf(ax.u, ax.v)); ax = { ax.u / l, ax.v / l };
            V2 P{ it.ou + o.u, it.ov + o.v }; bool ok = true;
            for (float t = 10; t <= 100 && ok; t += 5) {
                V2 q{ P.u + ax.u * t, P.v + ax.v * t };
                if (!groundOk(q.u - 2, q.v - 2, q.u + 2, q.v + 2)) ok = false;
                for (auto& o2 : z.items) if (fabsf(q.u - o2.u) < o2.w / 2 + 2 && fabsf(q.v - o2.v) < o2.d / 2 + 2) ok = false;
                for (auto& rd : z.roads) if (SegDist(rd, q.u, q.v) < kIndRoadHalf + 3) ok = false;
            }
            if (ok) { reserved.push_back({ item, { P.u + ax.u * 6, P.v + ax.v * 6, P.u + ax.u * 100, P.v + ax.v * 100 } }); ++n; }
        }
        if (n) Log("industry zone: %d input corridor(s) of '%s' kept free for its supplier", n, all[it.type].id.c_str());
    };
    std::vector<std::vector<char>> usedIn;                      // per item: its conveyor input ports taken
    auto syncUsed = [&]() { while (usedIn.size() < z.items.size()) usedIn.push_back(std::vector<char>(portsOf(z.items[usedIn.size()].type, 0, 0, 0, 12).size(), 0)); };
    int clusterPlaced = 0, clusterMiss = 0;
    // a supplier goes once a building that takes its product stands (processing round the final factory, then the mines
    // round the processing), pass after pass
    std::vector<int> pending = suppliers, order;
    for (int pass = 0; pass < 8 && !pending.empty(); ++pass) {
        std::vector<int> next2;
        for (int st : pending) {
            bool consumerHere = false;
            for (auto& it : z.items) for (auto& pr : all[st].prod) for (auto& cs : all[it.type].cons) if (pr.first == cs.first) consumerHere = true;
            for (int o : order) for (auto& pr : all[st].prod) for (auto& cs : all[o].cons) if (pr.first == cs.first) consumerHere = true;
            (consumerHere ? order : next2).push_back(st);
        }
        if (next2.size() == pending.size()) break;
        pending.swap(next2);
    }
    for (int st : pending) order.push_back(st);
    {   // depth first (test 2026-11-28): each supplier is followed by the one that feeds it, so a feeder takes the space in
        // front of its consumer's inputs before other branches spread there, and the kept-open corridor goes at once
        std::vector<int> left = order, dfs;
        auto feeds = [&](int a2, int b2) { for (auto& pr : all[a2].prod) for (auto& cs : all[b2].cons) if (pr.first == cs.first) return true; return false; };
        std::function<void(int)> visit = [&](int t) {
            dfs.push_back(t);
            for (size_t i = 0; i < left.size(); ++i) if (feeds(left[i], t)) { int f = left[i]; left.erase(left.begin() + i); visit(f); break; }
        };
        while (!left.empty()) { int t = left.front(); left.erase(left.begin()); visit(t); }
        order.swap(dfs);
        std::string ord; for (int t : order) { ord += all[t].id; ord += ' '; }
        Log("industry zone: supplier order %s", ord.c_str());
    }
    // How many free inputs a supplier type still has a way in to: a consumer of its product, an input not taken, and the
    // input's ray (10..100 m) clear of buildings, streets, engines and belts - with a candidate (box, engines, belts, the
    // input it takes) counted as placed. A candidate that leaves a later supplier with no way in at all is dropped
    // (test 2026-11-28: coal processing stood in front of two steel mill inputs, the iron processing plants got none).
    struct Cand2 { V2 c; float w = 0, d = 0; std::vector<IndZone::Conv> belts; std::vector<IndZone::Engine> engs; int cons = -1, in = -1; };
    auto waysIn = [&](int sup, const Cand2& x) {
        int n = 0;
        for (size_t ci2 = 0; ci2 < z.items.size(); ++ci2) {
            const IndItem& cons = z.items[ci2];
            bool takes = false; for (auto& pr : all[sup].prod) for (auto& cs : all[cons.type].cons) if (pr.first == cs.first) takes = true;
            if (!takes) continue;
            auto ins = portsOf(cons.type, cons.rot, cons.ou, cons.ov, 12);
            for (size_t k = 0; k < ins.size(); ++k) {
                if (usedIn[ci2][k] || ((int)ci2 == x.cons && (int)k == x.in)) continue;
                const Port& C = ins[k]; bool ok = true;
                for (float t = 10; t <= 100 && ok; t += 5) {
                    V2 q{ C.first.u + C.axis.u * t, C.first.v + C.axis.v * t };
                    if (!groundOk(q.u - 2, q.v - 2, q.u + 2, q.v + 2)) ok = false;
                    if (x.w > 0 && fabsf(q.u - x.c.u) < x.w / 2 + 2 && fabsf(q.v - x.c.v) < x.d / 2 + 2) ok = false;
                    for (auto& it : z.items) if (fabsf(q.u - it.u) < it.w / 2 + 2 && fabsf(q.v - it.v) < it.d / 2 + 2) ok = false;
                    for (auto& rd : z.roads) if (SegDist(rd, q.u, q.v) < kIndRoadHalf + 3) ok = false;
                    for (auto& e : z.engines) if (hypotf(q.u - e.o.u, q.v - e.o.v) < 8) ok = false;
                    for (auto& e : x.engs) if (hypotf(q.u - e.o.u, q.v - e.o.v) < 8) ok = false;
                }
                V2 E{ C.first.u + C.axis.u * 100, C.first.v + C.axis.v * 100 };
                for (auto& cv2 : z.convs) if (segsCross(C.first, E, cv2.a, cv2.b)) ok = false;
                for (auto& b : x.belts) if (segsCross(C.first, E, b.a, b.b)) ok = false;
                if (ok) ++n;
            }
        }
        return n;
    };
    size_t orderPos = 0;
    std::vector<char> second(order.size(), 0); std::vector<int> gaveUp;         // a supplier left out goes round once more at the end (its consumer may come later)
    for (size_t oi = 0; oi < order.size(); ++oi) {
        const int st = order[oi];
        orderPos = oi + 1;
        auto missed = [&]() { if (!second[oi]) { order.push_back(st); second.push_back(1); } };
        auto placedOk = [&]() {                         // its feeders that gave up earlier get one more go now
            for (size_t g = 0; g < gaveUp.size(); ++g) {
                bool f = false; for (auto& pr : all[gaveUp[g]].prod) for (auto& cs : all[st].cons) if (pr.first == cs.first) f = true;
                if (!f) continue;
                order.push_back(gaveUp[g]); second.push_back(1); --clusterMiss;
                Log("industry zone: '%s' tried again now that '%s' stands", all[gaveUp[g]].id.c_str(), all[st].id.c_str());
                gaveUp.erase(gaveUp.begin() + g); --g;
            }
        };
        syncUsed();
        std::vector<int> later(order.begin() + orderPos, order.end()); std::vector<int> laterBase;
        for (int p : later) laterBase.push_back(waysIn(p, Cand2{}));
        auto blocksLater = [&](const Cand2& x) {
            for (size_t q = 0; q < later.size(); ++q) if (laterBase[q] > 0 && waysIn(later[q], x) == 0) return true;
            return false;
        };
        const bool feed = needsFeed(st);
        // the kept-open corridors of the consumers this supplier feeds are its own way in: out of the obstacles meanwhile
        std::vector<std::pair<int, PathSeg>> heldOut;
        reserved.erase(std::remove_if(reserved.begin(), reserved.end(), [&](const std::pair<int, PathSeg>& r) {
            bool takes = false; for (auto& pr : all[st].prod) for (auto& cs : all[z.items[r.first].type].cons) if (pr.first == cs.first) takes = true;
            if (takes) heldOut.push_back(r);
            return takes; }), reserved.end());
        auto giveBack = [&](int fed) { for (auto& r : heldOut) if (r.first != fed) reserved.push_back(r); };
        // Planned layout first (user, 2026-11-28): a straight corridor out of a free input of the consumer - consumer input
        // <- engine (front output facing the input) <- supplier (its output facing the engine's top input), all on the
        // input's axis. The corridor is tried at growing lengths, so a second supplier of the same consumer stands
        // behind the first one; the shortest corridor that fits wins. Only when no corridor fits, the free route search.
        {
            const BuildingType* et = engType >= 0 ? &all[engType] : nullptr;
            const Conn* eci = nullptr; const Conn* eco = nullptr;
            if (et) for (auto& c : et->conns) { if (c.kind == 12 && !eci) eci = &c; if (c.kind == 13 && !eco && fabsf(c.x) < 1) eco = &c; }
            float bestC = 1e9f; IndItem bIt{}; IndZone::Engine bE{}; IndZone::Conv b1{}, b2{}; int bCons = -1, bIn = -1;
            int rj[9] = {}, nIn = 0, bx[3] = {};
            PathSeg bSpur{}; bool bNeed = false;
            for (size_t ci2 = 0; ci2 < z.items.size() && eci && eco; ++ci2) {
                const IndItem& cons = z.items[ci2];
                bool takes = false; for (auto& pr : all[st].prod) for (auto& cs : all[cons.type].cons) if (pr.first == cs.first) takes = true;
                if (!takes) continue;
                auto ins = portsOf(cons.type, cons.rot, cons.ou, cons.ov, 12);
                for (size_t k = 0; k < ins.size(); ++k) {
                    if (usedIn[ci2][k]) continue; ++nIn;
                    const Port& C = ins[k]; 
                    // the corridor may leave the input at 0 / +25 / -25 deg (the game takes 35): two corridors from the inputs of
                    // a pair (6 m apart) part, so both get their engine (test 2026-11-28: steel mill inputs come in pairs)
                    for (int dk = 0; dk < 3; ++dk) {
                    const float dl = (dk == 0 ? 0.0f : dk == 1 ? 25.0f : -25.0f) / 57.29578f;
                    V2 ax{ C.axis.u * cosf(dl) - C.axis.v * sinf(dl), C.axis.u * sinf(dl) + C.axis.v * cosf(dl) };
                    for (int rot = 0; rot < kIndOrients; ++rot) for (auto& lp : portsOf(st, rot, 0, 0, 13)) {
                        if (lp.axis.u * -ax.u + lp.axis.v * -ax.v < 0.6f) { ++rj[0]; continue; }          // the output must face back along the corridor
                        float w, d; IndDims(all[st], rot, w, d);
                        V2 off = IndTurn(rot, IndBox(all[st]).cx, IndBox(all[st]).cz);
                        float L1 = std::max(12.0f, (eci->y - lp.second) / 0.6f) + 2;
                        bool fit = false;
                        for (float Lb = 12; Lb <= 130 && !fit; Lb += 6) for (int sv = 0; sv < 21 && !fit; ++sv) {
                            // the supplier may stand off the corridor axis: belt within 30 deg of the engine input, 33 of its output
                            const float sOff[7] = { 0, 8, -8, 16, -16, 24, -24 };
                            float L1x = L1 + 12 * (sv / 7), s = sOff[sv % 7];
                            float phi = atan2f(ax.u, -ax.v);                                  // engine model z = -ax (front output towards the input)
                            V2 O{ C.first.u + ax.u * (Lb + eco->z), C.first.v + ax.v * (Lb + eco->z) };
                            V2 Eo{ O.u + eco->x * cosf(phi) - eco->z * sinf(phi), O.v + eco->x * sinf(phi) + eco->z * cosf(phi) };
                            V2 Ein{ O.u + eci->x * cosf(phi) - eci->z * sinf(phi), O.v + eci->x * sinf(phi) + eci->z * cosf(phi) };
                            V2 P{ Ein.u + ax.u * L1x - ax.v * s, Ein.v + ax.v * L1x + ax.u * s };   // the supplier's output port
                            { V2 bv{ Ein.u - P.u, Ein.v - P.v }; if (ang(V2{ -bv.u, -bv.v }, ax) > 30 || ang(bv, lp.axis) > 33) { ++rj[0]; continue; } }
                            V2 ou{ P.u - lp.first.u, P.v - lp.first.v };                       // supplier origin
                            V2 cu{ ou.u + off.u, ou.v + off.v };                               // and its box centre
                            if (!boxFree(cu.u, cu.v, w, d, 6, -1)) {
                                ++rj[1];
                                if (!groundOk(cu.u - w / 2 - 2, cu.v - d / 2 - 2, cu.u + w / 2 + 2, cu.v + d / 2 + 2)) ++bx[0];
                                else { bool hit = false; for (auto& o : z.items) if (fabsf(cu.u - o.u) < (w + o.w) / 2 + 6 && fabsf(cu.v - o.v) < (d + o.d) / 2 + 6) hit = true; ++bx[hit ? 1 : 2]; }
                                continue;
                            }
                            if (!boxFree(O.u, O.v, 12, 12, 10, -1)) { ++rj[2]; continue; }
                            if (fabsf(O.u - cu.u) < w / 2 + 16 && fabsf(O.v - cu.v) < d / 2 + 16) { ++rj[3]; continue; }
                            float roadD = 1e9f;
                            for (auto& cn : all[st].conns) if (cn.kind == 1) { V2 o = IndTurn(rot, cn.x, cn.z); for (auto& rd : z.roads) roadD = std::min(roadD, SegDist(rd, ou.u + o.u, ou.v + o.v)); for (auto& rd : z.spurs) roadD = std::min(roadD, SegDist(rd, ou.u + o.u, ou.v + o.v)); }
                            PathSeg spur{}; bool needSpur = false;
                            // a road exit closer than 15 m to the street axis leaves a driveway under the game's ~9 m minimum
                            // (net report 2026-11-28: a mirrored coal processing 12 m off the street - 188 driveways refused)
                            if (IndNeedsDrive(all[st]) && roadD < 15) { ++rj[6]; continue; }
                            if (roadD > 70) {
                                if (roadD > 260) { ++rj[4]; continue; }
                                if (!spurCheck(st, rot, ou.u, ou.v, { { P, Ein, 0, 0, "" }, { Eo, C.first, 0, 0, "" } }, { { engType, O, phi } }, cu, w, d, spur)) { ++rj[5]; continue; }
                                needSpur = true;
                            } else if (!driveOk(st, rot, ou.u, ou.v) ||
                                       !ownDriveClear(st, rot, ou.u, ou.v, { { P, Ein, 0, 0, "" }, { Eo, C.first, 0, 0, "" } }, { { engType, O, phi } })) { ++rj[6]; continue; }
                            if (!clearSeg(Eo, C.first, -1, (int)ci2, cu, w, d)) { ++rj[7]; continue; }
                            if (!clearSeg(P, Ein, -1, -1, cu, 0, 0)) { ++rj[8]; continue; }
                            if (feed && inputsOpen(st, rot, ou.u, ou.v, cu, w, d) == 0) { ++rj[5]; continue; }
                            if (blocksLater(Cand2{ cu, w, d, { { P, Ein, 0, 0, "" }, { Eo, C.first, 0, 0, "" } }, { { engType, O, phi } }, (int)ci2, (int)k })) { ++rj[5]; continue; }
                            float cost = Lb + L1x + fabsf(s) * 0.5f + roadD * 0.5f;
                            if (cost < bestC) { bSpur = spur; bNeed = needSpur; }
                            if (cost < bestC) {
                                bestC = cost; bIt = { st, cu.u, cu.v, w, d, rot, ou.u, ou.v, cu.u, cu.v, 0 }; bE = { engType, O, phi };
                                b1 = { P, Ein, lp.second, eci->y, "" }; b2 = { Eo, C.first, eco->y, C.second, "" }; bCons = (int)ci2; bIn = (int)k;
                            }
                            fit = true;                                                       // the shortest corridor for this port and turn
                        }
                    }
                    }   // corridor angle
                }
            }
            Log("industry zone: corridor for '%s': %d free inputs, rejects facing %d box %d engine %d eng-near %d far %d spur %d drive %d belt2 %d belt1 %d (box: ground %d item %d road %d)", all[st].id.c_str(), nIn, rj[0], rj[1], rj[2], rj[3], rj[4], rj[5], rj[6], rj[7], rj[8], bx[0], bx[1], bx[2]);
            if (bCons >= 0) {
                float rv = bIt.v, bd = 1e9f; for (float v : bandRoadV) if (fabsf(v - bIt.v) < bd) { bd = fabsf(v - bIt.v); rv = v; }
                bIt.rv = rv;
                z.items.push_back(bIt); syncUsed(); if (!bNeed) addDrive(bIt);
                usedIn[bCons][bIn] = 1;
                z.engines.push_back(bE); z.convs.push_back(b1); z.convs.push_back(b2);
                if (bNeed) laySpur(bSpur, all[st].id.c_str());
                giveBack(bCons);
                reserveInputs((int)z.items.size() - 1);
                ++clusterPlaced; placedOk();
                V3 wp = LocalToWorld(a, bIt.ou, bIt.ov, 0);
                Log("industry zone: '%s' placed in a straight corridor of '%s' at %.0f %.0f rot %d (%.0f m)", all[st].id.c_str(), all[z.items[bCons].type].id.c_str(), wp.x, wp.z, bIt.rot, bestC);
                continue;
            }
        }
        // spots all round every consumer of its product (side and behind too), cheap checks first, then the route search
        // on the nearest 30 of them; the cheapest route (belt + half the driveway) wins
        struct Cand { float d; IndItem it; int cons, in; float roadD; bool spur; };
        std::vector<Cand> cands;
        for (size_t ci2 = 0; ci2 < z.items.size(); ++ci2) {
            const IndItem& cons = z.items[ci2];
            bool takes = false; for (auto& pr : all[st].prod) for (auto& cs : all[cons.type].cons) if (pr.first == cs.first) takes = true;
            if (!takes) continue;
            auto ins = portsOf(cons.type, cons.rot, cons.ou, cons.ov, 12);
            for (size_t k = 0; k < ins.size(); ++k) {
                if (usedIn[ci2][k]) continue;
                const Port& C = ins[k];
                for (float r = 40; r <= 230; r += 15) for (float an = 0; an < 360; an += 20) {
                    V2 cu{ C.first.u + cosf(an / 57.3f) * r, C.first.v + sinf(an / 57.3f) * r };
                    for (int rot = 0; rot < kIndOrients; ++rot) {
                        float w, d; IndDims(all[st], rot, w, d);
                        V2 off = IndTurn(rot, IndBox(all[st]).cx, IndBox(all[st]).cz);
                        if (!boxFree(cu.u, cu.v, w, d, 6, -1)) continue;
                        float roadD = 1e9f;
                        for (auto& cn : all[st].conns) if (cn.kind == 1) { V2 o = IndTurn(rot, cn.x, cn.z); for (auto& rd : z.roads) roadD = std::min(roadD, SegDist(rd, cu.u - off.u + o.u, cu.v - off.v + o.v)); for (auto& rd : z.spurs) roadD = std::min(roadD, SegDist(rd, cu.u - off.u + o.u, cu.v - off.v + o.v)); }
                        if (roadD > 260 || (IndNeedsDrive(all[st]) && roadD < 15)) continue;
                        bool sp = roadD > 70;
                        if (sp) { PathSeg tmp; if (!spurCheck(st, rot, cu.u - off.u, cu.v - off.v, {}, {}, cu, w, d, tmp)) continue; }
                        else if (!driveOk(st, rot, cu.u - off.u, cu.v - off.v)) continue;
                        // spots in front of the input (in the cone of its axis) first: they route; behind or beside rarely do
                        float offAxis = ang(V2{ cu.u - C.first.u, cu.v - C.first.v }, C.axis);
                        cands.push_back({ hypotf(cu.u - C.first.u, cu.v - C.first.v) + roadD * (sp ? 1.0f : 0.5f) + offAxis * 1.5f, { st, cu.u, cu.v, w, d, rot, cu.u - off.u, cu.v - off.v, cu.u, cu.v, 0 }, (int)ci2, (int)k, roadD, sp });
                    }
                }
            }
        }
        std::sort(cands.begin(), cands.end(), [](const Cand& x, const Cand& y) { return x.d < y.d; });
        {   // the nearest spots of every free input in turn (round robin): one crowded input does not use up the budget
            std::vector<std::vector<Cand>> byIn; std::vector<std::pair<int, int>> keys;
            for (auto& c : cands) {
                size_t g = 0; while (g < keys.size() && keys[g] != std::make_pair(c.cons, c.in)) ++g;
                if (g == keys.size()) { keys.push_back({ c.cons, c.in }); byIn.emplace_back(); }
                byIn[g].push_back(c);
            }
            for (size_t g = 0; g < keys.size(); ++g) Log("industry zone:   '%s' candidates at '%s' input %d: %d (nearest %.0f m)", all[st].id.c_str(), all[z.items[keys[g].first].type].id.c_str(), keys[g].second, (int)byIn[g].size(), byIn[g].empty() ? 0.0f : byIn[g][0].d);
            std::vector<Cand> rr;
            for (size_t r = 0; rr.size() < cands.size(); ++r) for (auto& g : byIn) if (r < g.size()) rr.push_back(g[r]);
            cands.swap(rr);
        }
        float bestCost = 1e9f; Chain bestCh; int bc = -1; PathSeg bestSp{}; for (long& r : rsc) r = 0; nearMiss[0] = 1e9f; int routesFound = 0, spurRej = 0, driveRej = 0; int evaluated = 0, sinceFound = 0;
        const DWORD t0 = GetTickCount();
        for (auto& c : cands) {
            if (evaluated >= 160 || (bc >= 0 && sinceFound >= 24) || GetTickCount() - t0 > 8000) break;   // count first: the same plan every time
            ++evaluated; if (bc >= 0) ++sinceFound;
            const IndItem& cons = z.items[c.cons];
            auto ins = portsOf(cons.type, cons.rot, cons.ou, cons.ov, 12);
            for (auto& Pp : portsOf(st, c.it.rot, c.it.ou, c.it.ov, 13)) {
                Chain ch = routeSearch(Pp, ins[c.in], c.cons, V2{ c.it.u, c.it.v }, c.it.w, c.it.d);
                if (ch.len > 1e8f) continue;
                ++routesFound;
                if (feed && inputsOpen(st, c.it.rot, c.it.ou, c.it.ov, V2{ c.it.u, c.it.v }, c.it.w, c.it.d) == 0) continue;
                if (blocksLater(Cand2{ V2{ c.it.u, c.it.v }, c.it.w, c.it.d, ch.belts, ch.engines, c.cons, c.in })) continue;
                PathSeg spSeg{};
                if (c.spur ? !spurCheck(st, c.it.rot, c.it.ou, c.it.ov, ch.belts, ch.engines, V2{ c.it.u, c.it.v }, c.it.w, c.it.d, spSeg)
                           : !ownDriveClear(st, c.it.rot, c.it.ou, c.it.ov, ch.belts, ch.engines)) { ++(c.spur ? spurRej : driveRej); continue; }
                float cost = ch.len + c.roadD * 0.5f + ch.engines.size() * 15.0f;
                if (cost < bestCost) { bestCost = cost; bestCh = ch; bc = (int)(&c - &cands[0]); bestSp = spSeg; }
            }
        }
        if (bc < 0) for (size_t ci2 = 0; ci2 < z.items.size(); ++ci2) {          // why: the consumer's free inputs and what blocks their rays
            const IndItem& cons = z.items[ci2];
            bool takes = false; for (auto& pr : all[st].prod) for (auto& cs : all[cons.type].cons) if (pr.first == cs.first) takes = true;
            if (!takes) continue;
            auto ins = portsOf(cons.type, cons.rot, cons.ou, cons.ov, 12);
            for (size_t k = 0; k < ins.size(); ++k) {
                const Port& C = ins[k]; const char* why = "free"; float at = 0;
                for (float t = 10; t <= 110 && !strcmp(why, "free"); t += 5) {
                    V2 q{ C.first.u + C.axis.u * t, C.first.v + C.axis.v * t }; at = t;
                    if (!groundOk(q.u - 2, q.v - 2, q.u + 2, q.v + 2)) why = "off ground";
                    for (auto& it : z.items) if (fabsf(q.u - it.u) < it.w / 2 + 2 && fabsf(q.v - it.v) < it.d / 2 + 2) why = all[it.type].id.c_str();
                    for (auto& rd : z.roads) if (SegDist(rd, q.u, q.v) < kIndRoadHalf + 3) why = "street";
                    for (auto& rd : z.spurs) if (SegDist(rd, q.u, q.v) < kIndRoadHalf + 3) why = "spur";
                    for (auto& e : z.engines) if (hypotf(q.u - e.o.u, q.v - e.o.v) < 8) why = "engine";
                }
                Log("industry zone:   '%s' input %d %s, h %.1f, axis %.2f %.2f: ray %s at %.0f m", all[cons.type].id.c_str(), (int)k, usedIn[ci2][k] ? "used" : "FREE", C.second, C.axis.u, C.axis.v, why, at);
            }
        }
        if (bc < 0) Log("industry zone:   route rejects: engine near path %ld, engine site %ld, engine in supplier %ld, first leg %ld, direct length %ld, angle %ld, blocked %ld; engines tried %ld; routes found %d, dropped for the spur %d, for the driveway %d; nearest miss: out %.0f deg, in %.0f deg, %.0f m, h %.1f -> %.1f (%s)",
                        rsc[0], rsc[1], rsc[2], rsc[3], rsc[4], rsc[5], rsc[6], rsc[7], routesFound, spurRej, driveRej, nearMiss[1], nearMiss[2], nearMiss[3], nearMiss[5], nearMiss[4], nearWhy.c_str());
        if (bc < 0) { giveBack(-1); if (!second[oi]) { missed(); Log("industry zone: '%s' tried again at the end", all[st].id.c_str()); continue; } gaveUp.push_back(st); ++clusterMiss; Log("industry zone: '%s' - no route with up to 3 engines from %d spots tried (%d candidates, %lu ms)", all[st].id.c_str(), evaluated, (int)cands.size(), GetTickCount() - t0); continue; }
        Cand& c = cands[bc];
        IndItem it = c.it;
        float rv = it.v, bd = 1e9f; for (float v : bandRoadV) if (fabsf(v - it.v) < bd) { bd = fabsf(v - it.v); rv = v; }
        it.rv = rv;
        z.items.push_back(it); syncUsed(); if (!c.spur) addDrive(it);
        usedIn[c.cons][c.in] = 1;
        for (auto& e : bestCh.engines) z.engines.push_back(e);
        for (auto& b : bestCh.belts) z.convs.push_back(b);
        if (c.spur) laySpur(bestSp, all[st].id.c_str());
        giveBack(c.cons);
        reserveInputs((int)z.items.size() - 1);
        ++clusterPlaced; placedOk();
        V3 wp = LocalToWorld(a, it.ou, it.ov, 0);
        Log("industry zone: '%s' placed by '%s' at %.0f %.0f turned %.0f deg%s, %.0f m of belt via %d engine(s) (%d spots tried, %lu ms)", all[st].id.c_str(), all[z.items[c.cons].type].id.c_str(),
            wp.x, wp.z, IndAngle(it.rot) * 57.3f, IndMirror(it.rot) ? " mirrored" : "", bestCh.len, (int)bestCh.engines.size(), evaluated, GetTickCount() - t0);
    }
    z.convMiss = clusterMiss;
    z.wanted += 0;
    z.skipped = rowsLeft + clusterMiss;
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
                        // nor in front of a driveway of a supplier placed later, nor where a spur street leaves (user, 2026-11-28:
                        // "the stop stands in front of the entrance")
                        for (auto& pd : predictedDrives) for (V2 e : { V2{ pd.u1, pd.v1 }, V2{ pd.u2, pd.v2 } })
                            if (fabsf(e.v - bandRoadV[b]) < kIndRoadHalf + 4 && fabsf(e.u - u) < hl + 12) bad = true;
                        for (auto& sp : z.spurs) if (fabsf(sp.v1 - bandRoadV[b]) < kIndRoadHalf + 4 && fabsf(sp.u1 - u) < hl + 12) bad = true;
                        for (auto& it2 : z.items) { const BuildingType& t2 = all[it2.type];
                            for (auto& cn : t2.conns) if (cn.kind == 1) { V2 o = IndTurn(it2.rot, cn.x, cn.z); float eu = it2.ou + o.u, ev = it2.ov + o.v;
                                if (fabsf(ev - bandRoadV[b]) < 40 && fabsf(eu - u) < hl + 12) bad = true; } }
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
        // footpaths: from a pedestrian entrance that looks towards its street, 6 m out, then straight to 2 m past the
        // street's edge; and a crossing over the street (the game joins a footpath to a road only by a crossing)
        for (auto& it : z.items) {
            const BuildingType& t = all[it.type];
            bool done = false, has = false;
            for (auto& c : t.conns) {
                if (c.kind != 0 || done) continue;
                has = true;
                V2 o = IndTurn(it.rot, c.x, c.z); o.u += it.ou; o.v += it.ov;
                V2 n = IndTurn(it.rot, c.dx, c.dz); float nl = hypotf(n.u, n.v);
                if (nl < 0.01f) continue;
                n.u /= nl; n.v /= nl;
                float toward = it.rv > o.v ? 1.0f : -1.0f;
                if (n.v * toward < 0.3f) continue;               // the entrance looks away from the street
                V2 P{ o.u, o.v + toward * 6 };   // straight towards the street: along a slanted entrance the path kinked   // 6 m: the game refuses footpath pieces under ~5.5 m, and a start 3 m from the entrance snapped back onto it
                float edge = it.rv - toward * (kIndRoadHalf + 2), farV = it.rv + toward * (kIndRoadHalf + 2);
                bool clash = false;                                 // not onto a driveway point
                for (auto& o2 : z.items) if (fabsf(o2.cu - P.u) < 4 && fabsf(o2.rv - it.rv) < 0.5f) clash = true;
                for (auto& sp : z.stops) if (fabsf(sp.ou - P.u) < 12 && fabsf(sp.rv - it.rv) < 0.5f) clash = true;
                // a car driveway has the way: no footpath along or across it (user, 2026-11-28: roads first, footpaths in what is left)
                for (auto& pd : predictedDrives) for (int q = 0; q <= 6 && !clash; ++q) { float vv = P.v + (edge - P.v) * q / 6; if (SegDist(pd, P.u, vv) < 5) clash = true; }
                for (auto& e : z.engines) for (int q = 0; q <= 8 && !clash; ++q) { float vv = P.v + (edge - P.v) * q / 8; if (fabsf(e.o.u - P.u) < 11 && fabsf(e.o.v - vv) < 11) clash = true; }
                for (auto& e : z.engines) if (fabsf(e.o.u - (o.u + P.u) / 2) < 11 && fabsf(e.o.v - (o.v + P.v) / 2) < 11) clash = true;
                for (auto& sp : z.spurs) for (int q = 0; q <= 6 && !clash; ++q) { float vv = P.v + (edge - P.v) * q / 6; if (SegDist(sp, P.u, vv) < kIndRoadHalf + 3) clash = true; }
                if (clash || fabsf(edge - o.v) < 5) continue;
                {   bool belt = false;              // a belt crosses it: no footpath there (the game refuses one or the other)
                    for (auto& cv2 : z.convs) for (int q = 0; q <= 20 && !belt; ++q) {
                        float bu = cv2.a.u + (cv2.b.u - cv2.a.u) * q / 20, bv = cv2.a.v + (cv2.b.v - cv2.a.v) * q / 20;
                        if (fabsf(bu - P.u) < 3 && ((bv - std::min(P.v, edge)) > -3 && (bv - std::max(P.v, edge)) < 3)) belt = true;
                    }
                    if (belt) continue; }
                // the crossing keeps 14 m from junctions on its street (driveway ends, spur starts, piece ends, stops): next to a
                // junction the game refuses it, the crossing went elsewhere and the footpath zig-zagged to it (user, 2026-11-28).
                // The nearest free spot within 24 m; the footpath goes to it in one straight piece.
                std::vector<float> busy;
                for (auto& pd : predictedDrives) for (V2 e : { V2{ pd.u1, pd.v1 }, V2{ pd.u2, pd.v2 } }) if (fabsf(e.v - it.rv) < kIndRoadHalf + 4) busy.push_back(e.u);
                for (auto& sp : z.spurs) if (fabsf(sp.v1 - it.rv) < kIndRoadHalf + 4) busy.push_back(sp.u1);
                for (auto& rd : z.roads) for (V2 e : { V2{ rd.u1, rd.v1 }, V2{ rd.u2, rd.v2 } }) if (fabsf(e.v - it.rv) < 0.5f) {
                    int n2 = 0; for (auto& q : z.roads) n2 += (fabsf(q.u1 - e.u) + fabsf(q.v1 - e.v) < 0.5f) + (fabsf(q.u2 - e.u) + fabsf(q.v2 - e.v) < 0.5f);
                    if (n2 != 2 || fabsf(rd.v1 - rd.v2) > 0.5f) busy.push_back(e.u);          // a real junction or end, not a cut in a straight street
                }
                for (auto& o2 : z.items) if (fabsf(o2.rv - it.rv) < 0.5f) busy.push_back(o2.cu);
                for (auto& sp : z.stops) if (fabsf(sp.rv - it.rv) < 0.5f) { busy.push_back(sp.ou - 12); busy.push_back(sp.ou + 12); }
                // an entrance closer than 15 m to the street: one straight piece to the crossing - a point 6 m out lay
                // within reach of the pavement and the game pulled it 4 m aside (the zig-zag of 2026-11-28)
                const bool oneShot = fabsf(edge - o.v) < 15;
                if (oneShot && fabsf(edge - o.v) < 6) continue;
                float cu = -1e9f;
                for (float dd : { 0.f, 4.f, -4.f, 8.f, -8.f, 12.f, -12.f, 16.f, -16.f, 20.f, -20.f, 24.f, -24.f }) {
                    if (fabsf(dd) > 0.6f * fabsf(edge - (oneShot ? o.v : P.v))) continue;   // a slant of at most ~30 deg (along the street edge it was refused)
                    bool ok = true; for (float b : busy) if (fabsf(b - (P.u + dd)) < 14) ok = false;
                    if (ok) { cu = P.u + dd; break; }
                }
                if (cu < -1e8f) continue;
                if (oneShot) z.links.push_back({ o.u, o.v, cu, edge });
                else { z.links.push_back({ o.u, o.v, P.u, P.v }); z.links.push_back({ P.u, P.v, cu, edge }); }
                { V3 wo = LocalToWorld(z.a, o.u, o.v, 0), wp = LocalToWorld(z.a, P.u, P.v, 0), wi = LocalToWorld(z.a, it.ou, it.ov, 0);
                  Log("industry zone: footpath of '%s' (origin %.1f %.1f, turn %d): entrance model %.2f %.2f -> %.1f %.1f, 6 m out %.1f %.1f, crossing at u %.1f", t.id.c_str(), wi.x, wi.z, it.rot, c.x, c.z, wo.x, wo.z, wp.x, wp.z, cu); }
                z.crosses.push_back({ cu, edge, cu, farV });
                done = true;
            }
            if (has && !done) ++z.linkMiss;
        }
        Log("industry zone: %d stops, %d footpath pieces, %d crossings, %d buildings without a straight footpath to their street", (int)z.stops.size(), (int)z.links.size(), (int)z.crosses.size(), z.linkMiss);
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

extern int g_indWireFrom, g_indJobsW, g_indOkW;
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
        j.rot = g_buildRotSign * (atan2f(z.a.uz, z.a.ux) + IndAngle(it.rot)); j.mirror = IndMirror(it.rot);
        jobs.push_back(j);
    }
    g_indJobsB = (int)z.items.size();
    int nd = 0;
    for (auto& sp : z.spurs) {                                  // after the buildings: they end on the building's road connection
        if (hypotf(sp.u2 - sp.u1, sp.v2 - sp.v1) < 9) continue;
        eng::InstantJob j; j.kind = 1; j.lineType = 1; j.a = LocalToWorld(z.a, sp.u1, sp.v1, 0); j.b = LocalToWorld(z.a, sp.u2, sp.v2, 0);
        jobs.push_back(j); ++nd;
    }
    for (auto& it : z.items) {
        if (!IndNeedsDrive(all[it.type])) continue;             // service nodes work without a driveway
        eng::InstantJob j; j.kind = 5; j.a = LocalToWorld(z.a, it.ou, it.ov, 0); j.lineType = 1;
        jobs.push_back(j); ++nd;
    }
    g_indJobsD = nd;
    g_indJobsE = 0; g_indJobsC = 0;                             // engines and conveyors: last phase (after the levelling retries)
    for (auto& l : z.links) {
        if (hypotf(l.u2 - l.u1, l.v2 - l.v1) < 2) continue;
        eng::InstantJob j; j.kind = 2; j.lineType = g_pathKind - 1;
        j.a = LocalToWorld(z.a, l.u1, l.v1, 0); j.b = LocalToWorld(z.a, l.u2, l.v2, 0); jobs.push_back(j);
    }
    g_indJobsP = (int)jobs.size() - g_indJobsS - g_indJobsR - g_indJobsB - g_indJobsD;
    // medium-voltage wires: each substation from the nearest transformer output (6 per transformer), port to port in
    // pieces of at most 60 m whose poles keep off the buildings and streets; overhead (type 10) like the district's
    g_indWireFrom = (int)jobs.size();
    {
        std::vector<const IndItem*> trafos, subs;
        for (auto& it : z.items) { if (all[it.type].id == "eletric_transformator") trafos.push_back(&it); else if (all[it.type].id == "eletric_substation") subs.push_back(&it); }
        std::vector<int> usedOut(trafos.size(), 0);
        auto portAt = [&](const IndItem& it, const Conn& c) { V2 o = IndTurn(it.rot, c.x, c.z); return V2{ it.ou + o.u, it.ov + o.v }; };
        auto bad = [&](float u, float v) {
            for (auto& o : z.items) if (fabsf(u - o.u) < o.w / 2 + 3 && fabsf(v - o.v) < o.d / 2 + 3) return true;
            for (auto& r : z.roads) if (SegDist(r, u, v) < 8) return true;
            return false;
        };
        static int wireChain = 50000;
        for (const IndItem* sb : subs) {
            const Conn* in = nullptr; for (auto& c : all[sb->type].conns) if (c.kind == 8) { in = &c; break; }
            if (!in || trafos.empty()) continue;
            V2 q = portAt(*sb, *in);
            int bt = -1; const Conn* bc = nullptr; float bd = 1e9f;
            for (size_t t = 0; t < trafos.size(); ++t) {
                if (usedOut[t] >= 6) continue;
                int k = 0;
                for (auto& c : all[trafos[t]->type].conns) if (c.kind == 9) {
                    if (k++ < usedOut[t]) continue;
                    V2 p = portAt(*trafos[t], c); float d = hypotf(p.u - q.u, p.v - q.v);
                    if (d < bd) { bd = d; bt = (int)t; bc = &c; }
                    break;
                }
            }
            if (bt < 0 || !bc) continue;
            ++usedOut[bt];
            V2 p = portAt(*trafos[bt], *bc);
            float len = hypotf(q.u - p.u, q.v - p.v); if (len < 1) continue;
            int n = std::max(1, (int)ceilf(len / 60.0f));
            std::vector<float> ts(n + 1); for (int i = 0; i <= n; ++i) ts[i] = (float)i / n;
            for (int i = 1; i < n; ++i) {
                if (!bad(p.u + (q.u - p.u) * ts[i], p.v + (q.v - p.v) * ts[i])) continue;
                for (float d = 1; d <= 25; d += 1) {
                    bool moved = false;
                    for (int sg = -1; sg <= 1 && !moved; sg += 2) {
                        float t = ts[i] + sg * d / len;
                        if (t > ts[i - 1] + 10 / len && t < 1 - 10 / len && !bad(p.u + (q.u - p.u) * t, p.v + (q.v - p.v) * t)) { ts[i] = t; moved = true; }
                    }
                    if (moved) break;
                }
            }
            ++wireChain;
            for (int i = 0; i < n; ++i) {
                eng::InstantJob j; j.kind = 3; j.lineType = 10; j.mgr = 0xfa20; j.sub = 0; j.arg = 10; j.chain = wireChain;
                j.a = LocalToWorld(z.a, p.u + (q.u - p.u) * ts[i], p.v + (q.v - p.v) * ts[i], 0);
                j.b = LocalToWorld(z.a, p.u + (q.u - p.u) * ts[i + 1], p.v + (q.v - p.v) * ts[i + 1], 0);
                if (i == 0) j.ha = bc->y;
                if (i == n - 1) j.hb = in->y;
                jobs.push_back(j);
            }
        }
        g_indJobsW = (int)jobs.size() - g_indWireFrom;
    }
    for (auto& c : z.crosses) {
        eng::InstantJob j; j.kind = 2; j.lineType = g_pathKind - 1;
        j.a = LocalToWorld(z.a, c.u1, c.v1, 0); j.b = LocalToWorld(z.a, c.u2, c.v2, 0); g_crossPending.push_back(j);
    }
    eng::QueueInstant(jobs);
    g_indRun = 1;
    Log("industry build: %d stops, %d street pieces, %d buildings, %d driveway checks, %d footpath pieces queued, %d crossings waiting", g_indJobsS, g_indJobsR, g_indJobsB, g_indJobsD, g_indJobsP, (int)z.crosses.size());
}

std::vector<int> g_indRetry;            // items refused for uneven ground: levelled, then built again
int g_indWireFrom = 1 << 30, g_indJobsW = 0, g_indOkW = 0;   // medium-voltage wire pieces at the end of the first batch
int g_indOkR = 0, g_indOkB = 0, g_indOkD = 0;
void IndTick() {
    IndZone& z = g_indZone; const auto& all = catalog::All();
    if (!g_open) CrossTick();                           // the pending crossings (district and zone) also when the panel is closed
    if (g_indRun == 1 && !eng::InstantBusy()) {
        std::vector<int> c; eng::InstantResults(c);
        g_indOkR = g_indOkB = g_indOkD = g_indOkS = g_indOkP = g_indOkC = g_indOkW = 0; g_indRetry.clear();
        const int S = g_indJobsS, R = S + g_indJobsR, B = R + g_indJobsB, D = B + g_indJobsD, E = D, C = D;
        for (size_t i = 0; i < c.size(); ++i) {
            int ii = (int)i;
            if (ii < S) g_indOkS += c[i] == -1;
            else if (ii < R) g_indOkR += c[i] == 1 || c[i] == 2;
            else if (ii < B) { int k = ii - R; if (c[i] == -1) ++g_indOkB; else if (c[i] == 10 && k < (int)z.items.size()) g_indRetry.push_back(k); }
            else if (ii < D) g_indOkD += c[i] == 1;
            else if (ii < E) g_indOkE += c[i] == -1;
            else if (ii < C) g_indOkC += c[i] == 1;
            else if (ii >= g_indWireFrom) g_indOkW += c[i] == 1;
            else g_indOkP += c[i] == 1;
        }
        if (g_indJobsW) Log("industry: medium-voltage wire pieces %d of %d", g_indOkW, g_indJobsW);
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
            j.rot = g_buildRotSign * (atan2f(z.a.uz, z.a.ux) + IndAngle(it.rot)); j.mirror = IndMirror(it.rot); jobs.push_back(j);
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
    if (g_indRun == 4 && !z.engines.empty() && g_indJobsE == 0 && !eng::InstantBusy()) {
        std::vector<eng::InstantJob> jobs;
        for (auto& e : z.engines) {
            eng::InstantJob j; j.kind = 0; j.type = all[e.type].id; j.a = LocalToWorld(z.a, e.o.u, e.o.v, 0);
            j.rot = g_buildRotSign * (atan2f(z.a.uz, z.a.ux) + e.ang); jobs.push_back(j);
        }
        for (auto& c : z.convs) {
            eng::InstantJob j; j.kind = 12; j.a = LocalToWorld(z.a, c.a.u, c.a.v, 0); j.b = LocalToWorld(z.a, c.b.u, c.b.v, 0); j.ha = c.ha; j.hb = c.hb;
            jobs.push_back(j);
        }
        g_indJobsE = (int)z.engines.size(); g_indJobsC = (int)z.convs.size();
        eng::QueueInstant(jobs);
        g_indRun = 5;
        return;
    }
    if (g_indRun == 5 && !eng::InstantBusy()) {
        std::vector<int> c; eng::InstantResults(c);
        g_indOkE = g_indOkC = 0;
        for (size_t i = 0; i < c.size(); ++i) { if ((int)i < g_indJobsE) g_indOkE += c[i] == -1; else g_indOkC += c[i] == 1; }
        g_indRun = 4;
    }
    if (g_indRun == 4 && (z.engines.empty() || g_indJobsE > 0)) {
        char t[280]; snprintf(t, sizeof(t), T("Построено: остановок %d/%d, улиц %d/%d, зданий %d/%d, подъездов %d/%d, конвейеров %d/%d, дорожек %d/%d (переходы — когда улицы достроят)"), g_indOkS, g_indJobsS, g_indOkR, g_indJobsR, g_indOkB, g_indJobsB, std::min(g_indOkD, g_indJobsD), g_indJobsD, g_indOkC, g_indJobsC, g_indOkP, g_indJobsP);
        g_indNote = t; g_indRun = 0;
        Log("industry summary: stops %d/%d, streets %d/%d, buildings %d/%d, driveways %d/%d, engines %d/%d, conveyors %d/%d, footpaths %d/%d", g_indOkS, g_indJobsS, g_indOkR, g_indJobsR, g_indOkB, g_indJobsB, std::min(g_indOkD, g_indJobsD), g_indJobsD, g_indOkE, g_indJobsE, g_indOkC, g_indJobsC, g_indOkP, g_indJobsP);
        diag::Count("industry.buildings_all_ok", g_indOkB == g_indJobsB);
        diag::Count("industry.driveways_all_ok", g_indOkD >= g_indJobsD);
        diag::DumpNow("industry build finished");
        {   // the network report of the zone, read back from the game (DistrictPlanner.report.txt, summary in the log)
            V3 c = LocalToWorld(z.a, (z.a.minU + z.a.maxU) / 2, (z.a.minV + z.a.maxV) / 2, 0);
            eng::InstantJob d; d.kind = 14; d.a = c; d.ha = std::max(z.a.maxU - z.a.minU, z.a.maxV - z.a.minV) / 2 + 30; eng::QueueInstant({ d });
        }
    }
    // test: DistrictPlanner.indtest = a 400 x 260 m zone at the view centre for the current chain, laid out and built
    static DWORD last = 0;
    if (GetTickCount() - last > 1000 && eng::Ready()) {
        last = GetTickCount();
        {   std::wstring xf = GameDir() + L"DistrictPlanner.convlab";   // debug: "x z ang" - a conveyor engine there (world angle, rad)
            float c3[3]; FILE* f = _wfopen(xf.c_str(), L"r"); int got = f ? fscanf(f, "%f %f %f", &c3[0], &c3[1], &c3[2]) : 0; if (f) fclose(f);
            if (got >= 2 && DeleteFileW(xf.c_str()) && !eng::InstantBusy()) {
                eng::InstantJob j; j.kind = 0; j.type = "conveyor_engine"; j.a = { c3[0], 0, c3[1] }; j.rot = got == 3 ? c3[2] : 0;
                eng::InstantJob d; d.kind = 13; d.a = j.a;
                eng::QueueInstant({ j, d });
            }
        }
        {   std::wstring xf = GameDir() + L"DistrictPlanner.xconv";     // debug: "x1 z1 y1 x2 z2 y2" (absolute heights) - conveyor job
            float c6[6]; FILE* f = _wfopen(xf.c_str(), L"r"); int got = f ? fscanf(f, "%f %f %f %f %f %f", &c6[0], &c6[1], &c6[2], &c6[3], &c6[4], &c6[5]) : 0; if (f) fclose(f);
            if (got == 6 && DeleteFileW(xf.c_str()) && !eng::InstantBusy()) {
                eng::InstantJob j; j.kind = 12; j.a = { c6[0], 0, c6[1] }; j.b = { c6[3], 0, c6[4] };
                j.ha = c6[2] - eng::TerrainHeight(c6[0], c6[1]); j.hb = c6[5] - eng::TerrainHeight(c6[3], c6[4]);
                eng::QueueInstant({ j });
            }
        }
        {   std::wstring xf = GameDir() + L"DistrictPlanner.placetest"; // debug: "type x z ang mirror" - one building, then its report
            char ty[64] = ""; float c4[4] = {}; FILE* f = _wfopen(xf.c_str(), L"r"); int got = f ? fscanf(f, "%63s %f %f %f %f", ty, &c4[0], &c4[1], &c4[2], &c4[3]) : 0; if (f) fclose(f);
            if (got >= 3 && !eng::InstantBusy() && DeleteFileW(xf.c_str())) {
                eng::InstantJob j; j.kind = 0; j.type = ty; j.a = { c4[0], 0, c4[1] }; j.rot = c4[2]; j.mirror = c4[3] != 0;
                eng::InstantJob d; d.kind = 14; d.a = j.a; d.ha = 60;
                eng::QueueInstant({ j, d });
            }
        }
        {   std::wstring xf = GameDir() + L"DistrictPlanner.netreport"; // debug: "x z [r]" - network report into DistrictPlanner.report.txt
            float c3[3] = { 0, 0, 300 }; FILE* f = _wfopen(xf.c_str(), L"r"); int got = f ? fscanf(f, "%f %f %f", &c3[0], &c3[1], &c3[2]) : 0; if (f) fclose(f);
            if (got >= 2 && !eng::InstantBusy() && DeleteFileW(xf.c_str())) { eng::InstantJob d; d.kind = 14; d.a = { c3[0], 0, c3[1] }; d.ha = c3[2]; eng::QueueInstant({ d }); }
        }
        {   std::wstring xf = GameDir() + L"DistrictPlanner.conndump";  // debug: "x z" - log the connections of the building there
            float c2[2]; FILE* f = _wfopen(xf.c_str(), L"r"); int got = f ? fscanf(f, "%f %f", &c2[0], &c2[1]) : 0; if (f) fclose(f);
            if (got == 2 && DeleteFileW(xf.c_str()) && !eng::InstantBusy()) { eng::InstantJob d; d.kind = 13; d.a = { c2[0], 0, c2[1] }; eng::QueueInstant({ d }); }
        }
        {   std::wstring xf = GameDir() + L"DistrictPlanner.dragworld"; // debug: "x1 z1 x2 z2" - drag the current game tool there with the real mouse
            float c4[5] = {}; FILE* f = _wfopen(xf.c_str(), L"r"); int got = f ? fscanf(f, "%f %f %f %f %f", &c4[0], &c4[1], &c4[2], &c4[3], &c4[4]) : 0; if (f) fclose(f);
            if (got >= 4 && DeleteFileW(xf.c_str())) {
                LineJob job; V3 A{ c4[0], 0, c4[1] }, B{ c4[2], 0, c4[3] }; A.y = eng::TerrainHeight(A.x, A.z); B.y = eng::TerrainHeight(B.x, B.z);
                bool ok = Clickable(A) && Clickable(B);
                auto step = [&](const V3& w, int action, int frames) { job.pos.push_back(w); job.action.push_back(action); job.frames.push_back(frames); };
                V3 mid{ (A.x + B.x) / 2, (A.y + B.y) / 2, (A.z + B.z) / 2 };
                if (c4[4] == 1) { step(A, 0, 20); step(A, 3, 4); step(A, 0, 12); step(mid, 0, 12); step(B, 0, 16); step(B, 3, 4); step(B, 0, 20); }   // two clicks
                else { step(A, 0, 20); step(A, 3, 12); step(mid, 3, 12); step(B, 3, 20); step(B, 0, 10); }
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
        // then logistics tokens: "<product>=<mode 0..3>", "store:<product>", "final" (final product warehouse)
        if (FILE* f = _wfopen(tf.c_str(), L"r")) {
            if (fscanf(f, "%63s", want) != 1) want[0] = 0;
            char tok[64];
            if (want[0]) { g_indMode.clear(); g_indStore.clear(); g_indStoreFinal = false; }
            while (fscanf(f, "%63s", tok) == 1) {
                std::string t = tok; size_t eq = t.find('=');
                if (eq != std::string::npos) g_indMode[t.substr(0, eq)] = atoi(t.c_str() + eq + 1);
                else if (t.rfind("store:", 0) == 0) g_indStore[t.substr(6)] = true;
                else if (t == "final") g_indStoreFinal = true;
                else if (!t.empty() && isdigit((unsigned char)t[0])) g_indPerYear = (float)atof(t.c_str());   // a number: tonnes a year
                Log("indtest: logistics '%s'", tok);
            }
            fclose(f);
        }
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
                std::vector<V3> pts = { Q(40, -200), Q(640, -200), Q(640, 200), Q(40, 200) };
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
    // the zone map style: roads orange bands with kerbs, footpaths green, conveyors purple
    for (auto& r : z.roads) DrawBand(dl, Sample(z.a, r.u1, r.v1, r.u2, r.v2), g_drawRoadW, IM_COL32(255, 140, 30, 175));
    for (auto& r : z.spurs) DrawBand(dl, Sample(z.a, r.u1, r.v1, r.u2, r.v2), g_drawRoadW, IM_COL32(255, 140, 30, 175));
    for (auto& l : z.links) DrawBand(dl, Sample(z.a, l.u1, l.v1, l.u2, l.v2), 2.5f, IM_COL32(110, 235, 110, 210));
    for (auto& e : z.engines) { ImVec2 q; if (Proj(LocalToWorld(z.a, e.o.u, e.o.v), q)) dl->AddCircleFilled(q, 6, IM_COL32(230, 120, 30, 240)); }
    for (auto& c : z.convs) DrawBand(dl, Sample(z.a, c.a.u, c.a.v, c.b.u, c.b.v), 2.0f, IM_COL32(170, 90, 220, 230));
    for (auto& l : z.crosses) DrawPolyline(dl, Sample(z.a, l.u1, l.v1, l.u2, l.v2), IM_COL32(255, 255, 255, 220), 3.0f);
    for (auto& sp : z.stops) { ImVec2 q; if (Proj(LocalToWorld(z.a, sp.ou, sp.ov), q)) { dl->AddRectFilled(ImVec2(q.x - 7, q.y - 7), ImVec2(q.x + 7, q.y + 7), IM_COL32(40, 110, 220, 230)); dl->AddText(ImVec2(q.x - 4, q.y - 8), IM_COL32(255, 255, 255, 255), "A"); } }
    if (z.access) DrawBand(dl, Sample(z.a, z.accessSeg.u1, z.accessSeg.v1, z.accessSeg.u2, z.accessSeg.v2), g_drawRoadW, IM_COL32(255, 140, 30, 175));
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
        if (t) FlowSameLine(118 + 4);
        bool active = g_pick && g_pickInd && g_drawTool == t;
        if (ImGui::Button(active ? T("Отмена") : names[t], ImVec2(118, 0))) { g_pick = !active; g_pickInd = !active; g_pickPark = false; g_drawTool = t; g_pickZone = false; g_draft.clear(); g_brushCells.clear(); }
    }
    if (g_drawTool == 2 && g_pickInd && g_pick && !g_brushCells.empty()) { FlowSameLine(BtnW(T("Готово"), true)); if (ImGui::SmallButton(T("Готово"))) FinishBrush(); }
    ImGui::EndDisabled();
    bool re = false;
    ImGui::SetNextItemWidth(FitW(160)); re |= ImGui::SliderFloat(NL(T("отступ от улицы, м")), &g_indSetback, 6, 20, "%.0f");
    FlowSameLine(); ImGui::SetNextItemWidth(FitW(160)); re |= ImGui::SliderFloat(NL(T("зазор между зданиями, м")), &g_indGap, 3, 20, "%.0f");
    re |= ImGui::Checkbox(T("узлы сетей в зоне (подстанция, вода, канализация, тепло)"), &g_indNodes);
    re |= ImGui::Checkbox(T("конвейеры между заводами цепочки"), &g_indConv);
    re |= ImGui::Checkbox(T("остановки и пешеходные дорожки (тип остановки и пешая доступность — из настроек района)"), &g_indStops);
    FlowSameLine(); ImGui::TextDisabled("(?)"); ImGui::SetItemTooltip("%s", T("Узлы обслуживают заводы в радиусе. Подвести к ним линии от источников (трансформатор, водокачка, котельная) пока нужно самому или вкладкой «Сети» района."));
    if (re && g_indZone.ok && !ImGui::IsMouseDown(0)) GenIndustry();
    if (!g_indNote.empty()) ImGui::TextWrapped("%s", g_indNote.c_str());
    ImGui::BeginDisabled(!g_indZone.ok || g_indZone.items.empty() || eng::InstantBusy() || !eng::InstantSupported());
    if (ImGui::Button(T("Построить промзону"), ImVec2(220, 0))) IndBuild();
    ImGui::EndDisabled();
    FlowSameLine(BtnW(T("Разложить заново"), false));
    if (ImGui::Button(T("Разложить заново"), ImVec2(160, 0)) && g_indZone.ok) GenIndustry();
    FlowSameLine(BtnW(T("Сбросить##ind"), false));
    if (ImGui::Button(T("Сбросить##ind"), ImVec2(110, 0))) { g_indZone = IndZone(); g_indNote.clear(); }
}

// ===== the industry window and its toggle button (third button under the planner and parks buttons) =====
bool g_indOpen = false;
void IndPanel() {
    ImGui::SetNextWindowSize(ImVec2(640, 720), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(820, 110), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("##dp_industry", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; } WrapText();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 wp = ImGui::GetWindowPos(); float ww = ImGui::GetWindowWidth(); const float hh = 36;
    dl->AddRectFilled(wp, ImVec2(wp.x + ww, wp.y + hh), IM_COL32(150, 82, 36, 255), ImGui::GetStyle().WindowRounding, ImDrawFlags_RoundCornersTop);
    const char* title = T(":: Промышленность ::"); ImVec2 ts = ImGui::CalcTextSize(title);
    dl->AddText(ImVec2(wp.x + (ww - ts.x) / 2, wp.y + (hh - ts.y) / 2), IM_COL32(255, 250, 230, 255), title);
    TitleVersion(true);
    ImGui::SetCursorPos(ImVec2(ww - 32, 6));
    if (ImGui::InvisibleButton("##iclose", ImVec2(24, 24))) g_indOpen = false;
    ImVec2 c(wp.x + ww - 20, wp.y + 18);
    dl->AddLine(ImVec2(c.x - 6, c.y - 6), ImVec2(c.x + 6, c.y + 6), IM_COL32(255, 240, 220, 230), 2.5f);
    dl->AddLine(ImVec2(c.x - 6, c.y + 6), ImVec2(c.x + 6, c.y - 6), IM_COL32(255, 240, 220, 230), 2.5f);
    ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().WindowPadding.x, hh + 8));
    ImGui::BeginChild("##indbody", ImVec2(0, 0)); WrapText();
    if (ImGui::BeginTabBar("##itabs")) {
        if (ImGui::BeginTabItem(T("Цепочка и промзона"))) { TabIndustry(); ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem(T("Готовые комплексы"))) { ReadyIndustryUi(); ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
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
    ButtonGameIcon(dl, p, sz, "bottomtab_metalurgy.png", g_indOpen, IM_COL32(150, 82, 36, 255));
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

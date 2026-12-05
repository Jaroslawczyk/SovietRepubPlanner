// ===== Park generator (included into ui.cpp inside its anonymous namespace) =====
// A separate tool under the planner's toggle button: the player outlines a zone the same way as a district; the zone
// is trimmed to the free ground (outside the district frame, off existing buildings, roads and footpaths), then
// filled with a grid of footpaths, a fountain in the middle (only with a water substation in reach: fountains fill
// from it), monuments in the blocks, and every outer path end is led to the nearest street or footpath.

struct ParkItem { int type; float u, v, w, d; int rot; float ou, ov; bool mir = false; };   // mir: the game's mirror (model z negated)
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
    std::vector<RoadSeg> ringRoads;             // the perimeter street (g_parkRing 2), built before everything else
    std::vector<PathSeg> surf;                  // decorative surface strips (the game's "second_road" tools)
    std::vector<V3> outline;                    // the zone as drawn (the axes are recomputed from it on a turn)
} g_park;
// user, 2026-11-30: "a straight rectangle comes out at an angle - let me turn it like the district layout";
// "a checkbox whether to join the nearest roads / footpaths"; "try the decorative surfaces in parks (with a checkbox)"
int   g_parkAxis = 0;                           // 0 along the zone's longest side, 1 along the streets nearby
float g_parkRot = 0;                            // extra turn of the layout, degrees
bool  g_parkJoin = true;                        // lead the outer path ends to the nearest streets / footpaths
bool  g_parkMirror = true;                      // decorations may be mirrored: pairs across a path come out symmetric (user, 2026-12-01)
bool  g_parkSurface = false; int g_parkSurfKind = 0;   // decorative surface on the square: l2, l3, l4, basic road
static const char* kSurfTool[4] = { "second_road_l2", "second_road_l3", "second_road_l4", "second_road_basicroad" };
static const int kSurfType[4] = { 2, 3, 4, 0 };   // line type (start r8 / update type): l2 = 2 seen in game, the others assumed by their order
bool  g_parkOpen = false, g_parkDirty = false, g_parkClip = true, g_parkFount = true;
// road round the park (user, 2026-11-29: "parks have no perimeter road button - a choice between a footpath and a road
// for cars"): 0 none, 1 footpath along the outline, 2 asphalt street with arcs at the corners; the park's own paths
// link to it like to any street
int   g_parkRing = 0;
float g_parkStep = 36;
// Park styles (user, 2026-11-28: "a huge set of parks"). layout: 0 grid, 1 ring walk + curved paths + round square,
// 2 straight alley along the long axis (cross alleys), 3 star of rays from a round square, 4 wandering forest trails.
// trees: 0 jittered grid, 1 poplar alley on the ring + groves, 2 rows along every path, 3 rows along the edge + groves,
// 4 dense mixed wood. decor: 0 few, 1 normal, 2 monuments first (the square in the middle). sport: 1 pitches, 2 + ferris wheel.
struct ParkStyleDef { const char* name; const char* tip; int layout; float step; int trees; float treeStep; int decor; int sport; };
const ParkStyleDef kParkStyles[] = {
    { "регулярный", "Сетка прямых дорожек, украшения в кварталах, деревья вразброс.", 0, 36, 0, 9, 1, 0 },
    { "пейзажный", "Кольцевая аллея по форме участка, изогнутые дорожки к круглой площади, тополя вдоль аллеи, рощи.", 1, 36, 1, 9, 1, 0 },
    { "сквер", "Круглая площадка с фонтаном или памятником, дорожки-лучи к краям, деревья по периметру.", 3, 36, 3, 8, 1, 0 },
    { "мемориальный", "Прямая аллея по длинной стороне, площадь с главным памятником, памятники парами вдоль аллеи, ряды тополей.", 2, 60, 2, 7, 2, 0 },
    { "бульвар", "Длинная аллея с рядами деревьев с обеих сторон и поперечными выходами — для узких полос.", 2, 80, 2, 8, 1, 0 },
    { "площадь", "Частая сетка дорожек, сходящаяся к площади с памятником, деревья только по краю.", 0, 20, 3, 8, 2, 0 },
    { "спортивный", "Сетка дорожек, в кварталах футбольные и теннисные площадки.", 0, 50, 0, 10, 0, 1 },
    { "парк отдыха", "Кольцевая аллея, колесо обозрения, спортивные площадки, рощи.", 1, 36, 1, 10, 1, 2 },
    { "лесопарк", "Извилистые тропы через густой смешанный лес, почти без построек.", 4, 36, 4, 6, 0, 0 },
};
const int kParkStyleN = (int)(sizeof(kParkStyles) / sizeof(kParkStyles[0]));
int   g_parkStyle = 1;
int   g_parkDensity = 50, g_parkDecor = 50;     // 0..100: trees and pitches (0 = no trees); statues and fountains (0 = none)
unsigned g_parkSeed = 1;                        // variant number in the seed P-<style>-<step>-<density>-<decor>-<n>
char  g_parkSeedText[64] = "";
// Which monuments / statues / fountains a park may use and how many of each (user, 2026-12-05: "in a park you cannot
// choose which monuments may be used and which not, and how many of them"). Key = building id; count 0 = as the
// set decides, N = exactly N (as far as they fit). Nothing in the map = every one allowed, set's choice.
// how many footpath links each decoration gets (user, 2026-12-05: "choose the number of connections to objects, from 1
// to the object's number of connection points"); 0 = all its entrances
int g_parkLinksPer = 1;   // default 1: every extra link of a 4-entrance statue made the game bend pieces into loops
// a link stays inside the park: sampled every 1.5 m from 2 m off the entrance (paths that went round outside the
// park's frame to an entrance on its outer side, user screenshot 2026-12-05)
bool ParkFree(float u, float v);
static bool ParkLinkInside(float u1, float v1, float u2, float v2) {
    float L = hypotf(u2 - u1, v2 - v1); if (L < 0.1f) return true;
    for (float t = std::min(2.0f, L); t <= L; t += 1.5f) { float u = u1 + (u2 - u1) * t / L, v = v1 + (v2 - v1) * t / L; if (!ParkFree(u, v)) return false; }
    return true;
}
struct ParkDecoPick { bool use = true; int count = 0; };
std::map<std::string, ParkDecoPick> g_parkDecoPick;
static bool IsParkDeco(const std::string& id) {
    std::string k = id; for (auto& c : k) c = (char)tolower((unsigned char)c);
    return k.rfind("monument", 0) == 0 || k.rfind("fountain", 0) == 0 || k.rfind("statue", 0) == 0;
}
static bool ParkDecoAllowed(const std::string& id) { auto it = g_parkDecoPick.find(id); return it == g_parkDecoPick.end() || it->second.use; }
static int ParkDecoCount(const std::string& id) { auto it = g_parkDecoPick.find(id); return it == g_parkDecoPick.end() || !it->second.use ? 0 : it->second.count; }
struct ParkRnd { unsigned s; float operator()() { s = s * 1664525u + 1013904223u; return (s >> 8) / 16777216.0f; } };
void ParkSeedCompose() { snprintf(g_parkSeedText, sizeof(g_parkSeedText), "P-%d-%d-%d-%d-%u", g_parkStyle + 1, (int)g_parkStep, g_parkDensity, g_parkDecor, g_parkSeed); }
bool ParkSeedParse(const char* s) {
    int st, step, de, dc; unsigned n;
    if (sscanf(s, " P-%d-%d-%d-%d-%u", &st, &step, &de, &dc, &n) != 5 || st < 1 || st > kParkStyleN) return false;
    g_parkStyle = st - 1; g_parkStep = step <= 0 ? kParkStyles[st - 1].step : (float)std::clamp(step, 16, 90);   // 0 = the style's own step g_parkDensity = std::clamp(de, 0, 100);
    g_parkDecor = std::clamp(dc, 0, 100); g_parkSeed = n;
    return true;
}
int   g_parkJobsT = 0;
// park trees (forest type names of the game, see eng::TreeTypes): leafy trees, poplars, pines, bushes
const char* kParkTrees[] = { "strom", "strom", "topol", "pine2", "pine3", "kriak", "kriak2" };
int   g_parkPathKind = 1;                       // 0 trail, 1 gravel, 2 asphalt
int   g_parkRun = 0;                            // 1 = jobs queued
int   g_parkJobsB = 0, g_parkJobsP = 0, g_parkJobsE = 0;   // E: decoration entrance checks (job kind 19)
std::vector<int> g_parkKinds;      // per queued park job: 0 decoration, 1 footpath piece, 2 tree
std::vector<eng::InstantJob> g_parkJobList;      // the queued jobs (refused footpaths go to g_crossPending)
extern std::vector<eng::InstantJob> g_crossPending;
std::string g_parkNote;
const float kPC = 5.0f;                         // mask cell
V2 ParkTurn(int rot, float x, float z) {     // the same quarter turns as the planner (model X along +u at rot 0)
    switch (rot & 3) { case 0: return { x, z }; case 1: return { -z, x }; case 2: return { -x, -z }; default: return { z, -x }; }
}

int ParkType(const char* id) {
    const auto& all = catalog::All();
    for (size_t i = 0; i < all.size(); ++i) if (all[i].id == id) return all[i].inMenu ? (int)i : -1;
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

#include "plants.inl"
#include "plantbrush.inl"

void GenPark() {
    Park& p = g_park;
    Area& a = p.a;
    p.paths.clear(); p.links.clear(); p.items.clear(); p.edge.clear(); p.trees.clear(); p.surf.clear();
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
    p.ringRoads.clear();
    std::vector<PathSeg> ringFoot;
    size_t nPlanRoads0 = planRoads.size(), nPlanFoot0 = planFoot.size();
    if (g_parkRing > 0 && !g_parkTextMode && a.local.size() >= 3) {
        // the street axis runs hw + 1 m inside the outline; a footpath 2.5 m inside
        auto ring = RingRoadAlong(a.local, g_parkRing == 2 ? 4.0f : 1.5f);
        nPlanRoads0 = planRoads.size(); nPlanFoot0 = planFoot.size();
        for (auto& rd : ring) {
            if (g_parkRing == 2) { p.ringRoads.push_back(rd); planRoads.push_back({ rd.u1, rd.v1, rd.u2, rd.v2 }); }
            else { ringFoot.push_back({ rd.u1, rd.v1, rd.u2, rd.v2 }); planFoot.push_back(ringFoot.back()); }
        }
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
    const ParkStyleDef& S = kParkStyles[std::clamp(g_parkStyle, 0, kParkStyleN - 1)];
    // everything random below comes from the seed: the same seed on the same ground gives the same park
    ParkRnd rnd{ g_parkSeed * 2654435761u + 0x9e37u };
    const float dens = g_parkDensity / 100.0f, deco = g_parkDecor / 100.0f;
    const float st = g_parkStep;
    const auto& all = catalog::All();
    // a water substation in reach: fountains fill from it
    p.water = false;
    {   std::vector<eng::WorldBld> world; eng::ListBuildings(world);
        V3 cw = LocalToWorld(a, cu, cv, 0);
        for (auto& w : world) if (w.id == "water_substation" && hypotf(w.pos.x - cw.x, w.pos.z - cw.z) < 240) p.water = true;
        if (g_area.ok) for (auto& n : g_plan.utilNodes[0]) { V3 x = LocalToWorld(g_area, n.u, n.v, 0); if (hypotf(x.x - cw.x, x.z - cw.z) < 240) p.water = true; }
    }
    // the style's decorations: the main one in the middle, small ones over the park, pitches and attractions
    std::vector<int> centre, small, sport;
    auto add = [&](std::vector<int>& to, std::initializer_list<const char*> ids) { for (auto id : ids) { int t = ParkType(id); if (t >= 0 && ParkDecoAllowed(id)) to.push_back(t); } };
    const bool fount = g_parkFount && p.water, statues = deco > 0.01f;
    if (S.decor == 2 && statues) add(centre, { "monument_statue_big", "monument_star" });
    if (fount) add(centre, { "fountain1", "fountain2", "fountain3" });
    if (statues) add(centre, { "monument_statue_big", "monument_star", "monument_statue_small" });
    if (fount && S.decor != 2) add(small, { "fountain3" });
    if (statues) add(small, { "monument_statue_small", "monument_molotok1", "monument_molotok2", "monument_emblem", "monument_star" });
    // decorations given a fixed count (any monument / statue of the game, DLC too); fountains only with water
    std::vector<std::pair<int, int>> fixedDeco;             // type, wanted count
    for (size_t t = 0; t < all.size(); ++t) {
        int n = IsParkDeco(all[t].id) ? ParkDecoCount(all[t].id) : 0;
        if (n <= 0) continue;
        std::string k = all[t].id; for (auto& c : k) c = (char)tolower((unsigned char)c);
        if (k.rfind("fountain", 0) == 0 && !p.water) continue;
        fixedDeco.push_back({ (int)t, n });
        if (std::find(small.begin(), small.end(), (int)t) == small.end() && std::find(centre.begin(), centre.end(), (int)t) == centre.end()) small.push_back((int)t);
    }
    auto decoFull = [&](int t) {                            // a fixed count reached
        for (auto& f : fixedDeco) if (f.first == t) { int n = 0; for (auto& it : p.items) n += it.type == t; return n >= f.second; }
        return false;
    };
    int wheel = S.sport == 2 ? ParkType("co_ferris_wheel") : -1;
    if (S.sport >= 1) add(sport, { "playground_football", "playground_tenis2" });   // the big old court is not in the game's menu
    if (centre.size() > 1 && rnd() < 0.5f) std::swap(centre[0], centre[1]);        // variant: the other main decoration
    if (wheel >= 0) centre.insert(centre.begin(), wheel);                            // leisure park: the wheel in the middle
    if (small.size() > 1) std::rotate(small.begin(), small.begin() + (size_t)(rnd() * small.size()) % small.size(), small.end());
    float centreR = 10;
    if (!centre.empty()) centreR = std::max(10.0f, hypotf(all[centre[0]].sx, all[centre[0]].sz) / 2 + 5);

    std::vector<float> gu, gv;
    std::vector<V2> ring;                       // ring walk (closed polyline), layouts 1 and 4
    float plazaR = 0;                           // radius of the round square in the middle (0 = none)
    bool hasCentre = false;                     // the middle is kept open for the main decoration
    struct Spot { V2 at; int hint; };           // places for small decorations; hint = start in the list (-1 = next one)
    std::vector<Spot> spots;
    float holeR = 0;                            // straight paths stop 6 m short of the square and are led to its nearest corner
    std::vector<V2> pzV;                        // corners of the square
    auto run = [&](bool alongU, float c, float lo, float hi) {
        // a straight line cut to runs over free ground (the cells 3 m on both sides of it must be free too, so a path
        // never grazes a wall)
        auto ok = [&](float t) {
            float u = alongU ? t : c, v = alongU ? c : t;
            if (holeR > 0 && hypotf(u - cu, v - cv) < holeR + 6) return false;
            return ParkFree(u, v) && (alongU ? ParkFree(u, v - 3) && ParkFree(u, v + 3) : ParkFree(u - 3, v) && ParkFree(u + 3, v));
        };
        auto push = [&](float t0, float t1) {
            if (t1 - t0 < 10) return;
            PathSeg sg = alongU ? PathSeg{ t0, c, t1, c } : PathSeg{ c, t0, c, t1 };
            p.paths.push_back(sg);
            // an end at the square: a short piece to its nearest corner (into a corner, not across a side: the game
            // drops pieces under 5 m, and a side cut in two would be two such pieces)
            for (int e = 0; e < 2 && !pzV.empty(); ++e) {
                float eu = e ? sg.u2 : sg.u1, ev = e ? sg.v2 : sg.v1;
                if (hypotf(eu - cu, ev - cv) > holeR + 8) continue;
                const V2* best = &pzV[0];
                for (auto& q : pzV) if (hypotf(q.u - eu, q.v - ev) < hypotf(best->u - eu, best->v - ev)) best = &q;
                p.paths.push_back({ eu, ev, best->u, best->v });
            }
        };
        float t0 = -1;
        for (float t = lo; t <= hi + 0.01f; t += 1.0f) {
            bool k = ok(t);
            if (k && t0 < 0) t0 = t;
            if (!k && t0 >= 0) { push(t0, t - 1.0f); t0 = -1; }
        }
        if (t0 >= 0) push(t0, hi);
    };
    auto makePlaza = [&](float r, float rot) {  // a 12-sided ring round the middle (sides >= 5.2 m: the game's minimum)
        std::vector<V2> pz;
        for (int i = 0; i < 12; ++i) { float t = rot + 6.2831853f * i / 12; pz.push_back({ cu + cosf(t) * r, cv + sinf(t) * r }); }
        for (auto& q : pz) if (!ParkFree(q.u, q.v)) return std::vector<V2>();
        for (int i = 0; i < 12; ++i) p.paths.push_back({ pz[i].u, pz[i].v, pz[(i + 1) % 12].u, pz[(i + 1) % 12].v });
        plazaR = r; pzV = pz;
        return pz;
    };
    // the square for the first main decoration whose square fits the ground (and stays 12 m inside the ring walk)
    auto tryPlaza = [&](float rot) {
        for (size_t k = 0; k <= centre.size(); ++k) {
            float r = k < centre.size() ? std::max(10.0f, hypotf(all[centre[k]].sx, all[centre[k]].sz) / 2 + 5) : 10.0f;
            bool ok = true;
            for (int i = 0; i < 12 && ok; ++i) { float t = rot + 6.2831853f * i / 12; ok = ParkFree(cu + cosf(t) * r, cv + sinf(t) * r); }
            for (auto& q : ring) if (hypotf(q.u - cu, q.v - cv) < r + 12) ok = false;
            if (!ok) continue;
            if (k < centre.size()) std::rotate(centre.begin(), centre.begin() + k, centre.begin() + k + 1);
            centreR = r;
            return makePlaza(r, rot);
        }
        return std::vector<V2>();
    };
    auto ray = [&](V2 o, float ang, float minL) {   // a straight path outwards while the ground is free
        float du = cosf(ang), dv = sinf(ang), L = 0;
        for (float t = 1; t < 600; t += 1) {
            float u = o.u + du * t, v = o.v + dv * t;
            if (!ParkFree(u, v) || !ParkFree(u - dv * 3, v + du * 3) || !ParkFree(u + dv * 3, v - du * 3)) break;
            L = t;
        }
        if (L < minL) return 0.0f;
        p.paths.push_back({ o.u, o.v, o.u + du * L, o.v + dv * L });
        return L;
    };
    auto curve = [&](V2 A, V2 B, float bend) {  // a gentle S (quadratic Bezier, control point pushed sideways), ~8 m pieces
        float L = hypotf(B.u - A.u, B.v - A.v);
        if (L < 16) return false;
        V2 C{ (A.u + B.u) / 2 - (B.v - A.v) * bend, (A.v + B.v) / 2 + (B.u - A.u) * bend };
        int n = std::max(2, (int)(L / 8));
        std::vector<V2> cur;
        for (int i = 0; i <= n; ++i) { float t = (float)i / n, a0 = (1 - t) * (1 - t), a1 = 2 * (1 - t) * t, a2 = t * t;
            cur.push_back({ a0 * A.u + a1 * C.u + a2 * B.u, a0 * A.v + a1 * C.v + a2 * B.v }); }
        for (auto& q : cur) if (!ParkFree(q.u, q.v)) return false;
        for (size_t i = 0; i + 1 < cur.size(); ++i) p.paths.push_back({ cur[i].u, cur[i].v, cur[i + 1].u, cur[i + 1].v });
        return true;
    };
    // the spread of the free ground: an ellipse for the ring walk
    double suu = 0, svv = 0, suv = 0;
    for (int j = 0; j < p.H; ++j) for (int i = 0; i < p.W; ++i) if (p.m[(size_t)j * p.W + i]) {
        float du = p.u0 + (i + 0.5f) * kPC - cu, dv = p.v0 + (j + 0.5f) * kPC - cv; suu += du * du; svv += dv * dv; suv += du * dv; }
    suu /= p.cells; svv /= p.cells; suv /= p.cells;
    const float th = 0.5f * atan2f((float)(2 * suv), (float)(suu - svv));
    const float l1 = (float)((suu + svv) / 2 + sqrt((suu - svv) * (suu - svv) / 4 + suv * suv)), l2 = (float)((suu + svv) / 2 - sqrt((suu - svv) * (suu - svv) / 4 + suv * suv));
    const float ra = 1.73f * sqrtf(std::max(l1, 1.0f)), rb = 1.73f * sqrtf(std::max(l2, 1.0f));
    auto makeRing = [&](float amp, float ph, int harm) {
        for (float k = 0.8f; k > 0.25f; k -= 0.05f) {
            // sampled densely, then cut into equal ~8 m pieces along its length (equal steps of the angle gave pieces
            // under 5 m at the ends of a long thin ellipse)
            std::vector<V2> fine;
            for (int i = 0; i < 720; ++i) {
                float t = 6.2831853f * i / 720, w = 1 + amp * sinf(harm * t + ph);
                float x = cosf(t) * ra * k * w, y = sinf(t) * rb * k * w;
                fine.push_back({ cu + x * cosf(th) - y * sinf(th), cv + x * sinf(th) + y * cosf(th) });
            }
            float per = 0;
            for (size_t i = 0; i < fine.size(); ++i) per += hypotf(fine[(i + 1) % fine.size()].u - fine[i].u, fine[(i + 1) % fine.size()].v - fine[i].v);
            int n = std::max(12, (int)(per / 8));
            float stepL = per / n, acc = 0;
            std::vector<V2> pts{ fine[0] };
            for (size_t i = 0; i + 1 < fine.size() && (int)pts.size() < n; ++i) {
                acc += hypotf(fine[i + 1].u - fine[i].u, fine[i + 1].v - fine[i].v);
                if (acc >= stepL) { pts.push_back(fine[i + 1]); acc = 0; }
            }
            if (pts.size() > 12 && hypotf(pts.back().u - pts[0].u, pts.back().v - pts[0].v) < 6) pts.pop_back();   // closing piece too short
            bool ok = true;
            for (auto& q : pts) if (!ParkFree(q.u, q.v) || !ParkFree(q.u + 3, q.v) || !ParkFree(q.u - 3, q.v) || !ParkFree(q.u, q.v + 3) || !ParkFree(q.u, q.v - 3)) { ok = false; break; }
            if (ok) return pts;
        }
        return std::vector<V2>();
    };
    auto alongRing = [&](float every, float inset) {   // decoration spots on the ring's inner side
        float acc = every * rnd();
        for (size_t i = 0; i < ring.size(); ++i) {
            const V2 &x = ring[i], &y = ring[(i + 1) % ring.size()];
            acc += hypotf(y.u - x.u, y.v - x.v);
            if (acc < every) continue;
            acc = 0;
            float du = cu - x.u, dv = cv - x.v, dl = std::max(1.0f, hypotf(du, dv));
            spots.push_back({ { x.u + du / dl * inset, x.v + dv / dl * inset }, -1 });
        }
    };

    int lay = S.layout;
    if (lay == 1 || lay == 4) {
        // Landscape park (user, 2026-11-28: "prettier and livelier, not just straight paths"): a ring walk that follows
        // the shape of the free ground (an ellipse from its spread, with a wave from the seed)
        float amp = lay == 4 ? 0.12f + rnd() * 0.08f : 0.04f + rnd() * 0.06f;
        float ph = rnd() * 6.2831853f;
        int harm = lay == 4 ? 2 + (int)(rnd() * 3) : 3;
        ring = makeRing(amp, ph, harm);
        if (ring.empty()) lay = 0;              // the ground is too narrow for a ring: the grid
        else for (size_t i = 0; i < ring.size(); ++i) { const V2 &x = ring[i], &y = ring[(i + 1) % ring.size()]; p.paths.push_back({ x.u, x.v, y.u, y.v }); }
    }
    if (lay == 1) {
        // the round square in the middle and curved paths from it to the ring
        std::vector<V2> pz = tryPlaza(0);
        if (!pz.empty()) {
            hasCentre = true;
            int nc = rnd() < 0.5f ? 4 : (rnd() < 0.5f ? 3 : 6), off = (int)(rnd() * 12) % 12;
            float turn = (0.3f + rnd() * 0.35f) * (rnd() < 0.5f ? 1 : -1);
            float bend = (0.12f + rnd() * 0.16f) * (turn > 0 ? 1 : -1);
            for (int k = 0; k < nc; ++k) {
                const V2& A = pz[(off + k * 12 / nc) % 12];
                float ang = atan2f(A.v - cv, A.u - cu) + turn;
                size_t bi = 0; float bd = 1e9f;
                for (size_t i = 0; i < ring.size(); ++i) { float d = fabsf(remainderf(atan2f(ring[i].v - cv, ring[i].u - cu) - ang, 6.2831853f)); if (d < bd) { bd = d; bi = i; } }
                curve(A, ring[bi], bend);
            }
        }
        alongRing(150 - 100 * deco, 10);
    }
    if (lay == 4) {
        // forest trails: two or three wandering paths across the wood from one side of the ring to the other
        int nt = 2 + (rnd() < 0.5f ? 1 : 0);
        for (int k = 0; k < nt; ++k) {
            size_t n = ring.size(), i = (size_t)(rnd() * n) % n;
            size_t j = (i + n / 2 + (size_t)(rnd() * n / 4)) % n;
            curve(ring[i], ring[j], (rnd() - 0.5f) * 0.5f);
        }
        alongRing(220 - 140 * deco, 8);
    }
    if (lay == 2) {
        // the long alley along the frame's long side, cross alleys every step; memorial: a square with the main
        // monument in the middle and monuments in pairs along the alley
        bool memorial = S.decor == 2;
        if (memorial && !tryPlaza(0).empty()) { holeR = centreR; hasCentre = true; }
        run(true, cv, a.minU, a.maxU);
        if (!memorial) run(false, cu, a.minV, a.maxV);
        for (int k = 1; k < 60; ++k) for (int sg : { -1, 1 }) {
            float u = cu + sg * k * st;
            if (u > a.minU && u < a.maxU) run(false, u, a.minV, a.maxV);
        }
        float every = memorial ? 22 + 20 * (1 - deco) : 40 + 60 * (1 - deco);
        int pair = 0;
        for (float d = memorial ? centreR + 12 : every / 2; cu + d < a.maxU || cu - d > a.minU; d += every, ++pair)
            for (int sg : { -1, 1 }) for (int side : { -1, 1 }) spots.push_back({ { cu + sg * d, cv + side * 8.0f }, pair });
    }
    if (lay == 3) {
        // a square: the round square in the middle, 4 or 6 rays from its corners to the edges
        float a0 = 0.785398f + (rnd() - 0.5f) * 0.35f;
        std::vector<V2> pz = tryPlaza(a0);
        hasCentre = !pz.empty();
        int nr = rnd() < 0.5f ? 4 : 6;
        for (int k = 0; k < nr; ++k) {
            float ang = a0 + 6.2831853f * k / nr;
            V2 o = hasCentre ? pz[(size_t)(k * 12 / nr)] : V2{ cu, cv };
            float L = ray(o, ang, 10);
            if (L > 30) for (int side : { -1, 1 })
                spots.push_back({ { o.u + cosf(ang) * L * 0.55f - sinf(ang) * 7 * side, o.v + sinf(ang) * L * 0.55f + cosf(ang) * 7 * side }, k });
        }
    }
    std::vector<V2> blocks;                     // grid: block centres from the middle out
    if (lay == 0) {
        // grid of footpaths every step; the square style leads the lines into a round square, the others keep the
        // middle block open for the fountain / monument (lines shifted by half a step)
        bool sq = S.decor == 2;
        if (sq && !tryPlaza(0).empty()) { holeR = centreR; hasCentre = true; }
        float ou = sq ? 0 : st / 2 + (rnd() - 0.5f) * st * 0.4f, ov = sq ? 0 : st / 2 + (rnd() - 0.5f) * st * 0.4f;
        for (float u = cu - st * floorf((cu - a.minU) / st); u <= a.maxU; u += st) gu.push_back(u + ou);
        for (float v = cv - st * floorf((cv - a.minV) / st); v <= a.maxV; v += st) gv.push_back(v + ov);
        for (float v : gv) run(true, v, a.minU, a.maxU);
        for (float u : gu) run(false, u, a.minV, a.maxV);
        std::vector<std::pair<float, V2>> bs;
        for (size_t i = 0; i <= gu.size() && !gu.empty() && !gv.empty(); ++i) for (size_t j = 0; j <= gv.size(); ++j) {
            float bu = gu[0] - st / 2 + i * st, bv = gv[0] - st / 2 + j * st;
            if (ParkFree(bu, bv)) bs.push_back({ hypotf(bu - cu, bv - cv), { bu, bv } });
        }
        std::sort(bs.begin(), bs.end(), [](auto& x, auto& y) { return x.first < y.first; });
        for (auto& b : bs) blocks.push_back(b.second);
    }

    // decorations
    auto fits = [&](float bu, float bv, float w, float d) {
        for (float x = -w / 2 - 2; x <= w / 2 + 2.01f; x += 2.5f) for (float y = -d / 2 - 2; y <= d / 2 + 2.01f; y += 2.5f)
            if (!ParkFree(bu + x, bv + y)) return false;
        for (auto& s : p.paths) {          // 3 m clear of every path: points every 1.5 m (9 points per path let a statue
                                           // land on a long path between them - the game refused it, code 1, 2026-11-29)
            int nq = std::max(2, (int)(hypotf(s.u2 - s.u1, s.v2 - s.v1) / 1.5f));
            for (int q = 0; q <= nq; ++q) {
                float pu = s.u1 + (s.u2 - s.u1) * q / nq, pv = s.v1 + (s.v2 - s.v1) * q / nq;
                if (fabsf(pu - bu) < w / 2 + 3.0f && fabsf(pv - bv) < d / 2 + 3.0f) return false;
            }
        }
        for (auto& it : p.items) if (fabsf(bu - it.u) < (w + it.w) / 2 + 3 && fabsf(bv - it.v) < (d + it.d) / 2 + 3) return false;
        return true;
    };
    // A decoration turns (4 quarter turns, mirrored too when allowed) so that its footpath entrances face the nearest
    // path (user, 2026-12-01: turned only 0 / 90 deg, a statue's entrance looked away and its link looped round it);
    // across a path from one of the same kind it takes that one's mirror image (symmetric pairs, links alike).
    auto place = [&](float bu, float bv, const std::vector<int>& list, int start) {
        for (size_t k = 0; k < list.size(); ++k) {
            int t = list[(start + k) % list.size()];
            if (decoFull(t)) continue;
            // the partner across the nearest path, and the orientation that mirrors it
            int wantRot = -1; bool wantMir = false;
            {   float bd = 1e9f; const PathSeg* ns = nullptr;
                for (auto& s : p.paths) { float d = SegDist(s, bu, bv); if (d < bd) { bd = d; ns = &s; } }
                if (ns && bd < 30) {
                    float du = ns->u2 - ns->u1, dv = ns->v2 - ns->v1, L = hypotf(du, dv);
                    if (L > 0.1f) { du /= L; dv /= L; float nu = -dv, nv = du, h = (bu - ns->u1) * nu + (bv - ns->v1) * nv;
                        float ru = bu - 2 * h * nu, rv = bv - 2 * h * nv;
                        for (auto& it : p.items) if (it.type == t && hypotf(it.u - ru, it.v - rv) < 3) {
                            bool alongU = fabsf(du) >= fabsf(dv);
                            wantRot = alongU ? (4 - it.rot) & 3 : (6 - it.rot) & 3; wantMir = g_parkMirror ? !it.mir : it.mir; break; } }
                }
            }
            float bestS = 1e9f; int bRot = -1; bool bMir = false;
            for (int mir = 0; mir < (g_parkMirror ? 2 : 1); ++mir) for (int rot = 0; rot < 4; ++rot) {
                float w = (rot & 1) ? all[t].sz : all[t].sx, d = (rot & 1) ? all[t].sx : all[t].sz;
                if (!fits(bu, bv, w, d)) continue;
                V2 off = ParkTurn(rot, all[t].cx, mir ? -all[t].cz : all[t].cz);
                float sc = 0; int ne = 0;
                for (auto& c : all[t].conns) if (c.kind == 0) {
                    V2 o = ParkTurn(rot, c.x, mir ? -c.z : c.z); float eu = bu - off.u + o.u, ev = bv - off.v + o.v, md = 60, nqu = eu, nqv = ev;
                    for (auto& s : p.paths) { float qu, qv, d = SegDist(s, eu, ev, &qu, &qv); if (d < md) { md = d; nqu = qu; nqv = qv; } }
                    {   // the game starts a footpath along the entrance's own direction (outward from the object): a path
                        // lying to the side or behind makes it bend into a loop (in-game 2026-12-05)
                        float ou = eu - bu, ov = ev - bv, ol = hypotf(ou, ov), lu = nqu - eu, lv = nqv - ev, ll = hypotf(lu, lv);
                        if (ol > 0.1f && ll > 0.1f && (ou * lu + ov * lv) / (ol * ll) < 0.7f) sc += 60;
                    }
                    // an entrance closer than 7.5 m to a path cannot be linked: the game snaps the link's start onto the
                    // path and refuses it (entrance 5.4 m off - 4 links refused; 8 m off - built, 2026-12-01)
                    sc += md < 7.5f ? 40 + (7.5f - md) : md; ++ne;
                    if (!ParkFree(eu, ev)) sc += 100;            // entrance outside the park: its link would leave the frame
                }
                if (ne) sc /= ne;
                if (rot == wantRot && (mir != 0) == wantMir) sc -= g_parkMirror ? 4.0f : 1.0f;   // the symmetric partner
                sc += rot * 0.01f + mir * 0.005f;                                                 // stable choice
                if (sc < bestS) { bestS = sc; bRot = rot; bMir = mir != 0; }
            }
            if (bRot < 0) continue;
            float w = (bRot & 1) ? all[t].sz : all[t].sx, d = (bRot & 1) ? all[t].sx : all[t].sz;
            V2 off = ParkTurn(bRot, all[t].cx, bMir ? -all[t].cz : all[t].cz);
            ParkItem pi{ t, bu, bv, w, d, bRot, bu - off.u, bv - off.v }; pi.mir = bMir;
            p.items.push_back(pi);
            return true;
        }
        return false;
    };
    V2 centreAt{ cu, cv };
    if (lay == 0 && !hasCentre && !blocks.empty()) { centreAt = blocks[0]; blocks.erase(blocks.begin()); hasCentre = true; }
    if (hasCentre && !centre.empty()) place(centreAt.u, centreAt.v, centre, 0);
    // pitches and attractions first: they need the most room
    int nSport = 0;
    if (wheel >= 0 || !sport.empty()) {
        std::vector<V2> cand = blocks;
        if (lay != 0) {
            for (float v = a.minV + 7; v < a.maxV; v += 14) for (float u = a.minU + 7; u < a.maxU; u += 14) if (ParkFree(u, v)) cand.push_back({ u, v });
            for (size_t i = cand.size(); i > 1; --i) std::swap(cand[i - 1], cand[(size_t)(rnd() * i) % i]);
        }
        bool wheelIn = false; for (auto& it : p.items) wheelIn |= it.type == wheel;
        if (wheel >= 0 && !wheelIn) for (auto& c : cand) if (place(c.u, c.v, { wheel }, 0)) { ++nSport; break; }
        int want = std::max(1, (int)(p.cells * kPC * kPC / 10000 * (0.5f + 1.5f * dens)));    // per hectare
        for (auto& c : cand) { if (nSport >= want || sport.empty()) break; if (place(c.u, c.v, sport, nSport)) ++nSport; }
    }
    int smallNo = 0;
    if (!small.empty()) {
        for (auto& s : spots) if (place(s.at.u, s.at.v, small, s.hint < 0 ? smallNo : s.hint)) ++smallNo;
        for (auto& b : blocks) if (rnd() < deco * 0.8f && place(b.u, b.v, small, smallNo)) ++smallNo;
    }
    // fixed counts not reached yet: more spots over the free ground, near the paths first (short links)
    for (auto& f : fixedDeco) {
        int have = 0; for (auto& it : p.items) have += it.type == f.first;
        if (have >= f.second) continue;
        std::vector<std::pair<float, V2>> cand;
        for (float v = a.minV + 6; v < a.maxV; v += 6) for (float u = a.minU + 6; u < a.maxU; u += 6) if (ParkFree(u, v)) {
            float md = 1e9f; for (auto& s : p.paths) md = std::min(md, SegDist(s, u, v));
            cand.push_back({ fabsf(md - 12) + rnd() * 4, { u, v } });
        }
        std::sort(cand.begin(), cand.end(), [](auto& x, auto& y) { return x.first < y.first; });
        for (auto& c : cand) { if (have >= f.second) break; if (place(c.second.u, c.second.v, { f.first }, 0)) ++have; }
        if (have < f.second) Log("park: %s - %d of %d fit", all[f.first].id.c_str(), have, f.second);
    }
    // every footpath entrance of every decoration joined to the nearest path (user, 2026-11-30: "buildings in parks
    // are not joined to the footpath, or not all"); entrances under 6 m apart share one link; a link shorter than the
    // game's 5.5 m minimum lands further along the path
    int itemLinks = 0, itemFree = 0;
    for (auto& it : p.items) {
        std::vector<V2> done; std::vector<std::pair<float, PathSeg>> got;
        for (auto& c : all[it.type].conns) {
            if (c.kind != 0) continue;
            V2 o = ParkTurn(it.rot, c.x, it.mir ? -c.z : c.z);
            float su = it.ou + o.u, sv = it.ov + o.v;
            bool twin = false; for (auto& q : done) if (hypotf(q.u - su, q.v - sv) < 8) twin = true;   // (8 m: the game snapped a link from an entrance 7 m away onto the first link - refused, 2026-12-01)
            if (twin) continue;
            float bestL = 1e9f; PathSeg best{};
            for (auto& s : p.paths) {
                float qu, qv, d = SegDist(s, su, sv, &qu, &qv);
                // too short for the game: slide along the path until the link is 6.5 m long (5.5 m is the game's minimum;
                // a link planned at 5.5 came out 5.1 m after the pieces were joined at their nodes - refused, 2026-12-01)
                if (d < 6.5f) {
                    float L = hypotf(s.u2 - s.u1, s.v2 - s.v1); if (L < 0.1f) continue;
                    float slide = sqrtf(std::max(0.0f, 6.5f * 6.5f - d * d)) + 0.2f, tu = (s.u2 - s.u1) / L, tv = (s.v2 - s.v1) / L;
                    float t = (qu - s.u1) * tu + (qv - s.v1) * tv;
                    float t2 = t + slide <= L ? t + slide : t - slide; if (t2 < 0 || t2 > L) continue;
                    qu = s.u1 + tu * t2; qv = s.v1 + tv * t2; d = hypotf(qu - su, qv - sv);
                }
                // landing within 5 m of the path's own corner: on the corner (a cut that close leaves a piece the game drops)
                // (only when the link stays long enough there)
                // never onto a LOOSE path end: the game bends a piece drawn to a free end into that path's continuation
                // (loops round the statues and out of the park frame, user screenshot 2026-12-05)
                auto loose = [&](float eu, float ev) { int n = 0; for (auto& o : p.paths) n += hypotf(o.u1 - eu, o.v1 - ev) < 0.5f || hypotf(o.u2 - eu, o.v2 - ev) < 0.5f; return n < 2; };
                if (hypotf(qu - s.u1, qv - s.v1) < 5 && hypotf(s.u1 - su, s.v1 - sv) >= 6.5f && !loose(s.u1, s.v1)) { qu = s.u1; qv = s.v1; }
                else if (hypotf(qu - s.u2, qv - s.v2) < 5 && hypotf(s.u2 - su, s.v2 - sv) >= 6.5f && !loose(s.u2, s.v2)) { qu = s.u2; qv = s.v2; }
                if ((hypotf(qu - s.u1, qv - s.v1) < 3 && loose(s.u1, s.v1)) || (hypotf(qu - s.u2, qv - s.v2) < 3 && loose(s.u2, s.v2))) continue;
                // only between the path's first and last junction: past them the stub is a dead end the cleanup below
                // removes, and the link's point becomes a free end the game bends the link from (loops, 2026-12-05)
                {   float L = hypotf(s.u2 - s.u1, s.v2 - s.v1), lo = 1e9f, hi = -1e9f;
                    for (auto& o : p.paths) {
                        if (&o == &s) continue;
                        float ru = s.u2 - s.u1, rv = s.v2 - s.v1, qu2 = o.u2 - o.u1, qv2 = o.v2 - o.v1, den = ru * qv2 - rv * qu2;
                        if (fabsf(den) < 1e-6f) continue;
                        float t = ((o.u1 - s.u1) * qv2 - (o.v1 - s.v1) * qu2) / den, w = ((o.u1 - s.u1) * rv - (o.v1 - s.v1) * ru) / den;
                        if (t < -0.01f || t > 1.01f || w < -0.01f || w > 1.01f) continue;
                        lo = std::min(lo, t * L); hi = std::max(hi, t * L);
                    }
                    float tq = L > 0.1f ? ((qu - s.u1) * (s.u2 - s.u1) + (qv - s.v1) * (s.v2 - s.v1)) / L : 0;
                    if (hi < lo || tq < lo - 0.5f || tq > hi + 0.5f) continue;
                }
                d = hypotf(qu - su, qv - sv);
                float ou = su - it.u, ov = sv - it.v, ol = hypotf(ou, ov);
                bool facing = ol < 0.1f || ((qu - su) * ou + (qv - sv) * ov) / (ol * std::max(d, 0.1f)) >= 0.7f;   // see the placement score
                if (d >= 6.0f && d < bestL && facing && ParkLinkInside(su, sv, qu, qv)) { bestL = d; best = { su, sv, qu, qv }; }
            }
            if (bestL < 45) { got.push_back({ bestL, best }); done.push_back({ su, sv }); } else ++itemFree;
        }
        std::sort(got.begin(), got.end(), [](auto& x, auto& y) { return x.first < y.first; });
        size_t keep = g_parkLinksPer > 0 ? std::min(got.size(), (size_t)g_parkLinksPer) : got.size();
        for (size_t k = 0; k < keep; ++k) { p.links.push_back(got[k].second); ++itemLinks; }
    }
    // outer ends led to the nearest street (crossing it: the game joins a footpath to a finished road only by a
    // crossing) or footpath, up to 35 m away
    const bool ringLay = lay == 1 || lay == 4;
    std::vector<V2> ends;
    if (!ringLay) for (auto& s : p.paths) { ends.push_back({ s.u1, s.v1 }); ends.push_back({ s.u2, s.v2 }); }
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
    std::vector<V2> streetLinks;                // crossings over a street 35 m apart at least (the game refuses them closer)
    if (!g_parkJoin) ends.clear();
    for (auto& e : ends) {
        if (!ringLay) {          // an end shared by two pieces or lying on another path is a junction, not an outer end
            int deg = 0; bool on = false;
            for (auto& s : p.paths) {
                bool at = (fabsf(s.u1 - e.u) < 0.1f && fabsf(s.v1 - e.v) < 0.1f) || (fabsf(s.u2 - e.u) < 0.1f && fabsf(s.v2 - e.v) < 0.1f);
                if (at) ++deg; else if (SegDist(s, e.u, e.v) < 0.5f) on = true;
            }
            if (deg >= 2 || on) continue;
            if (plazaR > 0 && hypotf(e.u - cu, e.v - cv) < plazaR + 1) continue;   // led into the square
        }
        float bestD = 35; PathSeg best{}; bool found = false, toRoad = false;
        auto look = [&](const std::vector<PathSeg>& set, bool road) {
            for (auto& s : set) {
                float qu, qv, d = SegDist(s, e.u, e.v, &qu, &qv);
                if (d >= bestD || d < 3) continue;
                // to a street: the link ends ON its axis (the game joins it there, v0.96). Crossing 8 m past the axis
                // was refused whole and built in halves through the axis; the game crashed during such a park build
                // (2026-11-29, seed P-5-80-100-50-14132, six links over village streets)
                bestD = d; best = { e.u, e.v, qu, qv }; found = true; toRoad = road;
            }
        };
        look(foot, false); look(planFoot, false); look(roads, true); look(planRoads, true);
        if (found && toRoad) for (auto& q : streetLinks) if (hypotf(q.u - e.u, q.v - e.v) < 35) found = false;
        if (found) { p.links.push_back(best); ++linked; if (toRoad) streetLinks.push_back(e); }
    }
    // the perimeter ring joins the streets and footpaths outside: up to 4 links for a footpath ring, 2 short streets
    // for a road ring (a street piece may end on a node of another but not in its middle, so the ring leg is split
    // where the joining street meets it)
    if (g_parkJoin && (!p.ringRoads.empty() || !ringFoot.empty())) {
        const bool road = !p.ringRoads.empty();
        std::vector<std::pair<float, std::pair<V2, V2>>> cand;      // length, ring point -> outside point
        auto outside = [&](float u, float v, V2& q) {
            float best = 40; bool f = false;
            auto look = [&](const std::vector<PathSeg>& set, size_t n0, bool isRoad) {
                if (road && !isRoad) return;
                for (size_t k = 0; k < n0 && k < set.size(); ++k) {
                    float qu, qv, d = SegDist(set[k], u, v, &qu, &qv);
                    if (d < best && d > 3) { best = d; q = { qu, qv }; f = true; }
                }
            };
            look(roads, roads.size(), true); look(planRoads, nPlanRoads0, true);
            look(foot, foot.size(), false); look(planFoot, nPlanFoot0, false);
            return f ? best : -1.0f;
        };
        std::vector<PathSeg> legs;
        if (road) { for (auto& rd : p.ringRoads) if (!rd.curve) legs.push_back({ rd.u1, rd.v1, rd.u2, rd.v2 }); }
        else legs = ringFoot;
        for (size_t li = 0; li < legs.size(); ++li) {
            const PathSeg& L = legs[li]; float len = hypotf(L.u2 - L.u1, L.v2 - L.v1);
            for (float t = 12; t <= len - 12; t += 6) {
                V2 pt{ L.u1 + (L.u2 - L.u1) * t / len, L.v1 + (L.v2 - L.v1) * t / len }, q;
                float d = outside(pt.u, pt.v, q);
                if (d > 0) cand.push_back({ d + li * 1e-3f, { pt, q } });
            }
        }
        std::sort(cand.begin(), cand.end(), [](auto& x, auto& y) { return x.first < y.first; });
        std::vector<V2> used; int maxN = road ? 2 : 4;
        for (auto& c : cand) {
            if ((int)used.size() >= maxN) break;
            bool farOk = true; for (auto& u : used) if (hypotf(u.u - c.second.first.u, u.v - c.second.first.v) < (road ? 120.0f : 60.0f)) farOk = false;
            if (!farOk) continue;
            used.push_back(c.second.first);
            V2 a2 = c.second.first, b2 = c.second.second;
            if (road) {
                for (size_t k = 0; k < p.ringRoads.size(); ++k) {       // split the leg at the joint
                    RoadSeg& rd = p.ringRoads[k];
                    if (rd.curve || SegDist({ rd.u1, rd.v1, rd.u2, rd.v2 }, a2.u, a2.v) > 0.5f) continue;
                    RoadSeg second = rd; second.u1 = a2.u; second.v1 = a2.v; rd.u2 = a2.u; rd.v2 = a2.v;
                    p.ringRoads.insert(p.ringRoads.begin() + k + 1, second);
                    break;
                }
                RoadSeg j{ b2.u, b2.v, a2.u, a2.v, 8.0f };              // from the street outside (a T there) to the ring's node
                p.ringRoads.push_back(j);
            } else p.links.push_back({ a2.u, a2.v, b2.u, b2.v });
        }
        Log("park: perimeter %s, %d joins to the outside", road ? "street" : "footpath", (int)used.size());
    }
    // dead ends (user, 2026-11-30: "strange dead ends"): a path piece whose end touches nothing - no other piece, no
    // link, no decoration entrance, no outer link - is removed, again and again until every end leads somewhere
    {   int removed = 0;
        auto key = [](float u, float v) { return std::make_pair((int)lroundf(u * 4), (int)lroundf(v * 4)); };
        for (int pass = 0; pass < 40; ++pass) {
            std::map<std::pair<int, int>, int> deg;
            for (auto& s : p.paths) { deg[key(s.u1, s.v1)]++; deg[key(s.u2, s.v2)]++; }
            for (auto& s : p.links) { deg[key(s.u1, s.v1)] += 2; deg[key(s.u2, s.v2)] += 2; }   // a link end is anchored
            for (auto& s : ringFoot) { deg[key(s.u1, s.v1)] += 2; deg[key(s.u2, s.v2)] += 2; }
            bool any = false;
            for (size_t k = 0; k < p.paths.size();) {
                const PathSeg& s = p.paths[k]; bool dead = false;
                bool carries = false;          // a piece a link lands on stays (the decoration / street link needs it)
                for (auto& l : p.links) if (SegDist(s, l.u1, l.v1) < 0.6f || SegDist(s, l.u2, l.v2) < 0.6f) carries = true;
                if (carries) { ++k; continue; }
                for (int e = 0; e < 2 && !dead; ++e) {
                    float eu = e ? s.u2 : s.u1, ev = e ? s.v2 : s.v1;
                    if (deg[key(eu, ev)] >= 2) continue;
                    bool onOther = false;      // ending in the middle of another piece is a junction
                    for (size_t m = 0; m < p.paths.size() && !onOther; ++m) if (m != k && SegDist(p.paths[m], eu, ev) < 0.6f) onOther = true;
                    for (auto& l : p.links) if (!onOther && SegDist(l, eu, ev) < 0.6f) onOther = true;
                    if (!onOther) dead = true;
                }
                if (dead) { p.paths.erase(p.paths.begin() + k); ++removed; any = true; } else ++k;
            }
            if (!any) break;
        }
        // links to removed paths go too
        int lost = 0;
        for (size_t k = 0; k < p.links.size();) {
            const PathSeg& l = p.links[k]; bool ok = false;
            for (auto& s : p.paths) if (SegDist(s, l.u2, l.v2) < 0.6f || SegDist(s, l.u1, l.v1) < 0.6f) ok = true;
            for (auto& s : ringFoot) if (SegDist(s, l.u2, l.v2) < 0.6f || SegDist(s, l.u1, l.v1) < 0.6f) ok = true;
            if (!p.ringRoads.empty()) ok = true;
            if (ok) ++k; else { p.links.erase(p.links.begin() + k); ++lost; }
        }
        Log("park: %d dead-end path pieces removed, %d links lost with them; decoration entrances linked %d, left free %d", removed, lost, itemLinks, itemFree);
    }
    // decorative surface on the square (the game's area tool lays strips 2.4 m apart): the round square, or the ground
    // round the main decoration; the decorations' own footprints are left out
    if (g_parkSurface && !g_parkTextMode) {
        float R = plazaR > 0 ? plazaR - 1.5f : (hasCentre ? centreR + 2 : 0);
        V2 c0 = plazaR > 0 ? V2{ cu, cv } : centreAt;
        for (float dv = -R + 1.2f; R > 3 && dv <= R - 1.2f; dv += 2.4f) {
            float h = sqrtf(std::max(0.0f, R * R - dv * dv)); if (h < 1.5f) continue;
            std::vector<std::pair<float, float>> iv{ { c0.u - h, c0.u + h } };
            float v = c0.v + dv;
            for (auto& it : p.items) {
                if (fabsf(v - it.v) > it.d / 2 + 1.5f) continue;
                std::vector<std::pair<float, float>> nx;
                for (auto& x : iv) {
                    float a0 = it.u - it.w / 2 - 1.5f, a1 = it.u + it.w / 2 + 1.5f;
                    if (a1 <= x.first || a0 >= x.second) { nx.push_back(x); continue; }
                    if (a0 > x.first) nx.push_back({ x.first, a0 }); if (a1 < x.second) nx.push_back({ a1, x.second });
                }
                iv.swap(nx);
            }
            for (auto& x : iv) if (x.second - x.first >= 3) p.surf.push_back({ x.first, v, x.second, v });
        }
        Log("park: decorative surface '%s', radius %.0f m, %d strips", kSurfTool[g_parkSurfKind & 3], R, (int)p.surf.size());
    }
    // trees, 3 m clear of paths, links and decorations; density 0 = none
    if (dens > 0.01f) {
        const float ts = S.treeStep / (0.45f + dens * 1.1f);
        const int nT = (int)(sizeof(kParkTrees) / sizeof(kParkTrees[0]));
        auto pick = [&]() { return (int)(rnd() * nT) % nT; };
        auto addTree = [&](float tu, float tv, int type, float gap) {
            if (!ParkFree(tu, tv) || !ParkFree(tu + 2, tv) || !ParkFree(tu - 2, tv) || !ParkFree(tu, tv + 2) || !ParkFree(tu, tv - 2)) return;
            for (auto& s : p.paths) if (SegDist(s, tu, tv) < 3) return;
            for (auto& s : p.links) if (SegDist(s, tu, tv) < 3) return;
            for (auto& s : p.surf) if (SegDist(s, tu, tv) < 3) return;
            for (auto& it : p.items) if (fabsf(tu - it.u) < it.w / 2 + 3 && fabsf(tv - it.v) < it.d / 2 + 3) return;
            for (auto& t : p.trees) if (hypotf(t.first.u - tu, t.first.v - tv) < gap) return;
            p.trees.push_back({ { tu, tv }, type });
        };
        auto jitter = [&](float step, float gap, int pineShare) {
            for (float v = a.minV + step / 2; v < a.maxV; v += step) for (float u = a.minU + step / 2; u < a.maxU; u += step) {
                int t = (int)(rnd() * 100) < pineShare ? 3 + (rnd() < 0.5f ? 1 : 0) : pick();
                float du = (rnd() - 0.5f) * step * 0.6f, dv = (rnd() - 0.5f) * step * 0.6f;
                addTree(u + du, v + dv, t, gap);
            }
        };
        auto groves = [&](float gs) {           // groves of 3-6 mostly alike trees
            for (float v = a.minV + gs / 2; v < a.maxV; v += gs) for (float u = a.minU + gs / 2; u < a.maxU; u += gs) {
                float g0 = u + (rnd() - 0.5f) * gs * 0.7f, g1 = v + (rnd() - 0.5f) * gs * 0.7f;
                int n = 3 + (int)(rnd() * 4), type = pick();
                for (int k = 0; k < n; ++k) {
                    float an = rnd() * 6.2831853f, r = 2 + rnd() * 5;
                    int t = rnd() < 0.7f ? type : pick();
                    addTree(g0 + cosf(an) * r, g1 + sinf(an) * r, t, 3.5f);
                }
            }
        };
        auto rows = [&](const PathSeg& s, int type, float off) {   // a row on both sides of a path
            float L = hypotf(s.u2 - s.u1, s.v2 - s.v1); if (L < 0.1f) return;
            float nu = -(s.v2 - s.v1) / L, nv = (s.u2 - s.u1) / L;
            for (float t = ts / 2; t < L; t += ts) {
                float pu = s.u1 + (s.u2 - s.u1) * t / L, pv = s.v1 + (s.v2 - s.v1) * t / L;
                addTree(pu + nu * off, pv + nv * off, type, 3.5f); addTree(pu - nu * off, pv - nv * off, type, 3.5f);
            }
        };
        switch (S.trees) {
        case 0: jitter(ts, 3.5f, 0); break;
        case 1:                                 // a poplar alley along the ring walk, groves over the rest
            for (size_t i = 0; i < ring.size(); ++i) rows({ ring[i].u, ring[i].v, ring[(i + 1) % ring.size()].u, ring[(i + 1) % ring.size()].v }, 2, 4.5f);
            groves(ts * 2.6f); break;
        case 2: {                               // rows along every path (poplars for a memorial), a few trees in between
            int type = S.decor == 2 || rnd() < 0.5f ? 2 : 0;
            for (auto& s : p.paths) rows(s, type, 4.5f);
            jitter(ts * 2.4f, 4.0f, 0); break; }
        case 3:                                 // a row along the edge of the ground, sparse groves inside
            for (int j = 0; j < p.H; ++j) for (int i = 0; i < p.W; ++i) {
                auto at = [&](int x, int y) { return x >= 0 && y >= 0 && x < p.W && y < p.H && p.m[(size_t)y * p.W + x]; };
                if (!at(i, j) || (at(i - 1, j) && at(i + 1, j) && at(i, j - 1) && at(i, j + 1))) continue;
                // half a cell in from the edge (the edge cell's own centre fails the 2 m check)
                float iu = (float)at(i + 1, j) - (float)at(i - 1, j), iv = (float)at(i, j + 1) - (float)at(i, j - 1);
                addTree(p.u0 + (i + 0.5f) * kPC + iu * 2.5f, p.v0 + (j + 0.5f) * kPC + iv * 2.5f, 0, ts * 0.9f);
            }
            groves(ts * 4.0f); break;
        default: jitter(ts * 0.8f, 3.0f, 45); break;   // dense mixed wood, almost half pines
        }
        // the player's way of planting (plants.inl) instead of the set's own
        if (g_parkTreeMode != 0) {
            p.trees.clear();
            auto ring = [&](float ou, float ov, float r, int type, float gap) {
                int n = std::max(6, (int)(6.2831853f * r / gap));
                for (int k = 0; k < n; ++k) { float an = 6.2831853f * k / n; addTree(ou + cosf(an) * r, ov + sinf(an) * r, type, gap * 0.8f); }
            };
            auto itemRings = [&](int type) { for (auto& it : p.items) ring(it.u, it.v, std::max(it.w, it.d) / 2 + 4.5f, type, 4.0f); };
            double su = 0, sv = 0; int nc = 0; float ext = 1e9f;
            for (int j = 0; j < p.H; ++j) for (int i = 0; i < p.W; ++i) if (p.m[(size_t)j * p.W + i]) { su += p.u0 + (i + 0.5f) * kPC; sv += p.v0 + (j + 0.5f) * kPC; ++nc; }
            float mu = nc ? (float)(su / nc) : (a.minU + a.maxU) / 2, mv = nc ? (float)(sv / nc) : (a.minV + a.maxV) / 2;
            ext = std::min(a.maxU - a.minU, a.maxV - a.minV);
            switch (g_parkTreeMode) {
            case 1: jitter(ts, 3.5f, 30); break;                                         // random
            case 2: for (auto& s : p.paths) rows(s, 0, 4.5f);                            // along paths and objects
                    for (auto& s : p.links) rows(s, 5, 3.0f);
                    itemRings(6); break;
            case 3: for (auto& s : p.paths) rows(s, 2, 4.5f);                            // balance: alleys + groves
                    itemRings(5); groves(ts * 3.2f); break;
            default: {                                                                   // patterns and figures
                    float R = ext * 0.3f;
                    if (R > 10) {                                                        // a five-point star of bushes
                        for (int k = 0; k < 10; ++k) {
                            float a0 = -kPi / 2 + k * kPi / 5, a1 = -kPi / 2 + (k + 1) * kPi / 5;
                            float r0 = (k & 1) ? R * 0.42f : R, r1 = (k & 1) ? R : R * 0.42f;
                            float x0 = mu + cosf(a0) * r0, y0 = mv + sinf(a0) * r0, x1 = mu + cosf(a1) * r1, y1 = mv + sinf(a1) * r1;
                            float L = hypotf(x1 - x0, y1 - y0); int n = std::max(1, (int)(L / 3.5f));
                            for (int q = 0; q < n; ++q) addTree(x0 + (x1 - x0) * q / n, y0 + (y1 - y0) * q / n, 5 + (q & 1), 3.0f);
                        }
                        ring(mu, mv, R * 1.25f, 2, 5.0f);                                // a ring of poplars round it
                    }
                    itemRings(0);
                    for (float r = R * 1.25f + 12; r < ext * 0.7f; r += 14) ring(mu, mv, r, 3 + ((int)r & 1), 7.0f);   // outer rings of pines
                    break; }
            }
        }
    }
    if (g_parkTextMode) {                    // the inscription tab: only the letters, no paths, decorations or trees
        p.paths.clear(); p.items.clear(); p.links.clear(); p.trees.clear();
        std::vector<std::pair<V2, int>> dots; ParkPlantText(p, dots); p.trees.insert(p.trees.end(), dots.begin(), dots.end());
    }
    if (!g_parkTextMode) p.paths.insert(p.paths.end(), ringFoot.begin(), ringFoot.end());
    char b[200];
    snprintf(b, sizeof(b), T("%.2f га свободно (обрезано %.2f га), дорожек %d, украшений %d, выходов к дорогам %d"),
             p.cells * kPC * kPC / 10000.0f, p.cutCells * kPC * kPC / 10000.0f, (int)p.paths.size(), (int)p.items.size(), linked);
    g_parkNote = b;
    if (!p.trees.empty()) { char tb[80]; snprintf(tb, sizeof(tb), T(", деревьев %d"), (int)p.trees.size()); g_parkNote += tb; }
    ParkSeedCompose();
    Log("park %s (layout %d%s): %d cells (cut %d), paths %d, items %d (pitches %d), links %d, trees %d, water %d, square r %.0f", g_parkSeedText, lay,
        lay != S.layout ? ", no room for the ring" : "", p.cells, p.cutCells, (int)p.paths.size(), (int)p.items.size(), nSport, (int)p.links.size(), (int)p.trees.size(), (int)p.water, plazaR);
}

void SetParkArea(const std::vector<V3>& pts) {
    if (g_plTab) { PlantsSetArea(pts); return; }   // (the Plants tab: the zone is for planting)
    Park& p = g_park;
    p = Park(); p.ok = true; p.outline = pts;
    Area& a = p.a; a.ok = true; a.pts = pts;
    size_t n = pts.size(), best = 0; float bl = -1;
    for (size_t i = 0; i < n; ++i) { const V3 &x = pts[i], &y = pts[(i + 1) % n]; float l = hypotf(y.x - x.x, y.z - x.z); if (l > bl) { bl = l; best = i; } }
    const V3 &x = pts[best], &y = pts[(best + 1) % n];
    a.ux = (y.x - x.x) / bl; a.uz = (y.z - x.z) / bl; a.vx = -a.uz; a.vz = a.ux; a.o = x;
    if (g_parkAxis == 1) {   // the park's axes follow the streets in and round the zone (user, 2026-11-29: the boulevard was not parallel
        // to the streets already there): length-weighted mean direction of game road pieces within 40 m of the
        // outline's box, taken modulo 90 deg; the outline's longest side when there are none
        float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
        for (auto& q : pts) { x0 = std::min(x0, q.x); x1 = std::max(x1, q.x); z0 = std::min(z0, q.z); z1 = std::max(z1, q.z); }
        x0 -= 40; x1 += 40; z0 -= 40; z1 += 40;
        std::vector<std::vector<V3>> L; eng::ListNetLines(0xf7a0, L);
        // histogram of directions modulo 90 deg in 5-deg bins, weighted by length and nearness to the zone's centre
        // (a plain mean mixed the near slanted street with straight ones further off: in-game 2026-11-29)
        float cxm = (x0 + x1) / 2, czm = (z0 + z1) / 2, rad = std::max(x1 - x0, z1 - z0) / 2;
        float bins[18] = {}, tot = 0;
        for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) {
            float mx = (l[k].x + l[k + 1].x) / 2, mz = (l[k].z + l[k + 1].z) / 2;
            if (mx < x0 || mx > x1 || mz < z0 || mz > z1) continue;
            float dx = l[k + 1].x - l[k].x, dz = l[k + 1].z - l[k].z, len = hypotf(dx, dz);
            if (len < 3) continue;
            float ang = atan2f(dz, dx); while (ang < 0) ang += kPi / 2; while (ang >= kPi / 2) ang -= kPi / 2;
            float w = len / (1 + hypotf(mx - cxm, mz - czm) / std::max(20.0f, rad * 0.5f));
            bins[std::min(17, (int)(ang / (kPi / 36)))] += w; tot += len;
        }
        int bb = 0; float bw = 0;
        for (int k = 0; k < 18; ++k) { float w = bins[k] + 0.5f * (bins[(k + 17) % 18] + bins[(k + 1) % 18]); if (w > bw) { bw = w; bb = k; } }
        float sc = 0, ss = 0, bsum = 0;
        for (int d = -1; d <= 1; ++d) { int k = (bb + d + 18) % 18; float ang4 = 4 * (k + 0.5f) * (kPi / 36); sc += cosf(ang4) * bins[k]; ss += sinf(ang4) * bins[k]; bsum += bins[k]; }
        float allW = 0; for (float w : bins) allW += w;
        if (tot > 30 && bsum > 0.4f * allW) {                    // one direction clearly leads
            float ang = atan2f(ss, sc) / 4, base = atan2f(a.uz, a.ux);
            while (ang - base > kPi / 4) ang -= kPi / 2;        // the quarter turn nearest the outline's own axis
            while (ang - base < -kPi / 4) ang += kPi / 2;
            a.ux = cosf(ang); a.uz = sinf(ang); a.vx = -a.uz; a.vz = a.ux;
            Log("park: axes follow the streets nearby (%.0f m of road, %.1f deg)", tot, ang * 180 / kPi);
        }
    }
    if (fabsf(g_parkRot) > 0.01f) {    // the player's turn on top
        float ang = atan2f(a.uz, a.ux) + g_parkRot * kPi / 180;
        a.ux = cosf(ang); a.uz = sinf(ang); a.vx = -a.uz; a.vz = a.ux;
    }
    a.minU = a.minV = 1e9f; a.maxU = a.maxV = -1e9f;
    for (auto& q : pts) { V2 l = WorldToLocal(a, q); a.local.push_back(l); a.minU = std::min(a.minU, l.u); a.maxU = std::max(a.maxU, l.u); a.minV = std::min(a.minV, l.v); a.maxV = std::max(a.maxV, l.v); }
    GenPark();
}

// The pieces to build: every line cut where others meet it, and a piece under 5 m (the game refuses those) merged into
// its neighbour of the same line instead of being dropped - dropping it left a gap in the ring walk.
std::vector<PathSeg> ParkPieces(const std::vector<PathSeg>& segs, std::vector<int>* lineOf = nullptr) {
    auto nd = Noded(segs);
    std::vector<PathSeg> out;
    auto len = [](const PathSeg& q) { return hypotf(q.u2 - q.u1, q.v2 - q.v1); };
    for (size_t i = 0; i < nd.size();) {
        size_t j = i; while (j < nd.size() && nd[j].second == nd[i].second) ++j;   // the pieces of one line, in order
        std::vector<PathSeg> run;
        for (size_t k = i; k < j; ++k) run.push_back(nd[k].first);
        for (bool again = true; again && run.size() > 1;) {
            again = false;
            for (size_t k = 0; k < run.size(); ++k) {
                if (len(run[k]) >= 5) continue;
                if (k > 0 && (k + 1 == run.size() || len(run[k - 1]) <= len(run[k + 1]))) { run[k - 1].u2 = run[k].u2; run[k - 1].v2 = run[k].v2; }
                else { run[k + 1].u1 = run[k].u1; run[k + 1].v1 = run[k].v1; }
                run.erase(run.begin() + k); again = true; break;
            }
        }
        for (auto& q : run) if (len(q) >= 5) { out.push_back(q); if (lineOf) lineOf->push_back(nd[i].second); }
        i = j;
    }
    return out;
}

void ParkBuild() {
    if (eng::InstantBusy() || !g_park.ok) return;
    Park& p = g_park; const auto& all = catalog::All();
    std::vector<eng::InstantJob> jobs;
    g_parkKinds.clear();
    // order (user, 2026-11-29: "the square is planned one way and built another - build the paths, put the statues and
    // join them"): the decorations, then the paths, then the links from decorations / to streets, trees. Paths first was
    // tried: the game refused every statue next to a built path (code 1 - its construction yard is wider than the model,
    // 0 of 13 and 0 of 1 in two squares), while a path may pass 3 m from a standing statue. The plan mismatch came from
    // statues planned ON long paths (the clearance test sampled 9 points per path).
    std::vector<PathSeg> segs = p.paths; segs.insert(segs.end(), p.links.begin(), p.links.end());
    std::vector<int> lineOf; auto pieces = ParkPieces(segs, &lineOf);
    auto addPiece = [&](const PathSeg& q) {
        eng::InstantJob j; j.kind = 2; j.lineType = g_parkPathKind - 1;
        j.a = LocalToWorld(p.a, q.u1, q.v1, 0); j.b = LocalToWorld(p.a, q.u2, q.v2, 0);
        jobs.push_back(j); g_parkKinds.push_back(1);
    };
    for (auto& rd : p.ringRoads) {     // the perimeter street first: the park's links end on its axis
        eng::InstantJob j; j.kind = 1; j.lineType = 1; j.curve = rd.curve;
        j.a = LocalToWorld(p.a, rd.u1, rd.v1, 0); j.b = LocalToWorld(p.a, rd.u2, rd.v2, 0);
        jobs.push_back(j); g_parkKinds.push_back(1);
    }
    for (auto& s : p.surf) {           // decorative surface strips first: they lie under the paths and decorations
        eng::InstantJob j; j.kind = 3; j.mgr = 0xf7a8; j.lineType = kSurfType[g_parkSurfKind & 3]; j.sub = 0; j.arg = -20; j.type = kSurfTool[g_parkSurfKind & 3];
        j.a = LocalToWorld(p.a, s.u1, s.v1, 0); j.b = LocalToWorld(p.a, s.u2, s.v2, 0);
        jobs.push_back(j); g_parkKinds.push_back(1);
    }
    for (auto& it : p.items) {
        eng::InstantJob j; j.kind = 0; j.type = all[it.type].id;
        j.a = LocalToWorld(p.a, it.ou, it.ov, 0);
        j.rot = g_buildRotSign * (atan2f(p.a.uz, p.a.ux) + it.rot * kPi / 2); j.mirror = it.mir;
        jobs.push_back(j); g_parkKinds.push_back(0);
    }
    for (size_t k = 0; k < pieces.size(); ++k) if (lineOf[k] < (int)p.paths.size()) addPiece(pieces[k]);
    for (size_t k = 0; k < pieces.size(); ++k) if (lineOf[k] >= (int)p.paths.size()) addPiece(pieces[k]);
    // then every decoration's footpath entrances are read back from the game and joined where the game left them
    // loose (user, 2026-12-05: "the footpath is there but not joined to the monument")
    g_parkJobsE = 0;
    for (auto& it : p.items) {
        bool ped = false; for (auto& c : all[it.type].conns) ped |= c.kind == 0;
        if (!ped) continue;
        eng::InstantJob j; j.kind = 19; j.lineType = g_parkPathKind - 1; j.sub = g_parkLinksPer; j.a = LocalToWorld(p.a, it.ou, it.ov, 0);   // sub: entrances wanted (0 = all)
        jobs.push_back(j); g_parkKinds.push_back(3); ++g_parkJobsE;
    }
    g_parkJobsB = (int)p.items.size();
    g_parkJobsP = (int)pieces.size() + (int)p.ringRoads.size() + (int)p.surf.size();
    for (auto& t : p.trees) {           // trees last: the game plants saplings that grow over time
        eng::InstantJob j; j.kind = 6; j.type = ParkTreeType(t.second); j.a = LocalToWorld(p.a, t.first.u, t.first.v, 0);
        jobs.push_back(j); g_parkKinds.push_back(2);
    }
    g_parkJobsT = (int)p.trees.size();
    eng::QueueInstant(jobs);
    g_parkRun = 1;
    g_parkJobList = jobs;
    Log("park build: %d decorations, %d footpath pieces, %d trees queued", g_parkJobsB, g_parkJobsP, g_parkJobsT);
}

void ParkTick() {
    if (g_parkRun == 1 && !eng::InstantBusy()) {
        std::vector<int> c; eng::InstantResults(c);
        int b = 0, l = 0, tr = 0, en = 0;
        for (size_t i = 0; i < c.size() && i < g_parkKinds.size(); ++i) { int k = g_parkKinds[i]; if (k == 0) b += c[i] == -1; else if (k == 1) l += c[i] == 1; else if (k == 3) en += c[i] == 1; else tr += c[i] == 1; }
        char t[300]; snprintf(t, sizeof(t), T("Построено: украшений %d/%d, дорожек %d/%d, деревьев %d/%d"), b, g_parkJobsB, l, g_parkJobsP, tr, g_parkJobsT);
        g_parkNote = t;
        if (g_parkJobsE) { snprintf(t, sizeof(t), T(", входы украшений подключены: %d/%d"), en, g_parkJobsE); g_parkNote += t; } g_parkRun = 0;
        {   // refused footpath pieces (links over streets still under construction) are retried every 30 s like the
            // district's crossings (user, 2026-12-01: park paths stopped short of the road)
            // only pieces ending at a road (a crossing waiting for the street); others would never be taken
            std::vector<std::vector<V3>> R; eng::ListNetLines(0xf7a0, R);
            auto nearRoad = [&](const V3& q) { for (auto& l : R) for (size_t k = 0; k + 1 < l.size(); ++k) {
                float dx = l[k + 1].x - l[k].x, dz = l[k + 1].z - l[k].z, l2 = dx * dx + dz * dz; if (l2 < 0.01f) continue;
                float t = std::clamp(((q.x - l[k].x) * dx + (q.z - l[k].z) * dz) / l2, 0.0f, 1.0f);
                if (hypotf(l[k].x + dx * t - q.x, l[k].z + dz * t - q.z) < 9) return true; } return false; };
            int w = 0; for (size_t i = 0; i < c.size() && i < g_parkKinds.size() && i < g_parkJobList.size(); ++i)
                if (g_parkKinds[i] == 1 && c[i] != 1 && g_parkJobList[i].kind == 2 && (nearRoad(g_parkJobList[i].a) || nearRoad(g_parkJobList[i].b))) { g_crossPending.push_back(g_parkJobList[i]); ++w; }
            if (w) Log("park: %d refused footpath pieces wait for their streets (retried every 30 s)", w);
        }
        Log("park summary: decorations %d/%d, footpaths %d/%d, trees %d/%d, entrances joined %d/%d", b, g_parkJobsB, l, g_parkJobsP, tr, g_parkJobsT, en, g_parkJobsE);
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
        // DistrictPlanner.parktest: "[seed [dx dz [build 0/1 [w h]]]]" - a park round the view centre (+dx, dz), built unless build is 0
        std::wstring pf = GameDir() + L"DistrictPlanner.parktest";
        char arg[128] = "";
        if (FILE* f = _wfopen(pf.c_str(), L"r")) { if (!fgets(arg, sizeof(arg), f)) arg[0] = 0; fclose(f); }
        if (!eng::InstantBusy() && DeleteFileW(pf.c_str())) {
            char seed[64] = ""; float dx = 0, dz = 0, w = 160, h = 110; int build = 1, surf = 0;
            sscanf(arg, "%63s %f %f %d %f %f %d", seed, &dx, &dz, &build, &w, &h, &surf);   // surf: decorative surface kind + 1
            if (surf > 0) { g_parkSurface = true; g_parkSurfKind = (surf - 1) & 3; }
            if (seed[0] == 'P') ParkSeedParse(seed);
            {   // test: DistrictPlanner.parktext = "<planting mode 0-4> [text]" - the way of planting and a text of plants
                std::wstring tf = GameDir() + L"DistrictPlanner.parktext";
                if (FILE* f = _wfopen(tf.c_str(), L"rb")) {
                    char line[128] = ""; size_t nr = fread(line, 1, sizeof(line) - 1, f); line[nr] = 0; fclose(f); DeleteFileW(tf.c_str());
                    int mode = 0, used = 0; sscanf(line, "%d %n", &mode, &used);
                    g_parkTreeMode = std::clamp(mode % 10, 0, 4); if (mode >= 10) g_parkTextThick = mode / 10;   // tens: letter thickness
                    char* txt = line + used; txt[strcspn(txt, "\r\n")] = 0;
                    strncpy(g_parkText, txt, sizeof(g_parkText) - 1); g_parkTextOn = g_parkText[0] != 0; g_parkTextMode = g_parkTextOn;
                    Log("park test: planting mode %d, text '%s'", g_parkTreeMode, g_parkText);
                }
            }
            V3 c; if (ViewCentre(c)) {
                c.x += dx; c.z += dz;
                std::vector<V3> pts = { { c.x - w / 2, 0, c.z - h / 2 }, { c.x + w / 2, 0, c.z - h / 2 }, { c.x + w / 2, 0, c.z + h / 2 }, { c.x - w / 2, 0, c.z + h / 2 } };
                for (auto& q : pts) q.y = eng::TerrainHeight(q.x, q.z);
                SetParkArea(pts); g_parkOpen = true;
                if (build) ParkBuild();
            }
        }
    }
}

void DrawPark() {
    PlantsDraw();
    if (!g_park.ok) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    DrawPolyline(dl, [&] { auto o = g_park.a.pts; if (!o.empty()) o.push_back(o[0]); for (auto& q : o) q.y = eng::TerrainHeight(q.x, q.z) + 0.3f; return o; }(), IM_COL32(120, 220, 120, 200), 2.0f);
    if (g_park.cutCells > 0) for (auto& e : g_park.edge) DrawPolyline(dl, e, IM_COL32(40, 160, 60, 160), 1.5f);   // only where the zone was cut
    for (auto& s : g_park.surf) DrawBand(dl, Sample(g_park.a, s.u1, s.v1, s.u2, s.v2), 2.4f, IM_COL32(170, 170, 160, 170));
    // the zone map style: roads orange bands with kerbs, footpaths green bands, trees as crowns of ~3 m (user, 2026-11-30:
    // "mark the trees more visibly")
    for (auto& s : g_park.ringRoads) DrawBand(dl, Sample(g_park.a, s.u1, s.v1, s.u2, s.v2), g_drawRoadW, IM_COL32(255, 140, 30, 175));
    for (auto& s : g_park.paths) DrawBand(dl, Sample(g_park.a, s.u1, s.v1, s.u2, s.v2), 2.5f, IM_COL32(110, 235, 110, 210));
    for (auto& s : g_park.links) DrawBand(dl, Sample(g_park.a, s.u1, s.v1, s.u2, s.v2), 2.5f, IM_COL32(60, 200, 90, 230));
    const auto& all = catalog::All();
    for (auto& t : g_park.trees) {
        V3 c = LocalToWorld(g_park.a, t.first.u, t.first.v), e{ c.x + 3.0f, c.y, c.z }; ImVec2 sp, se;
        if (!Proj(c, sp) || !Proj(e, se)) continue;
        float r = std::max(4.0f, hypotf(se.x - sp.x, se.y - sp.y));
        dl->AddCircleFilled(sp, r, IM_COL32(20, 110, 35, 235), 12); dl->AddCircle(sp, r, IM_COL32(230, 255, 210, 230), 12, 1.5f);
    }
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
    ImGui::SetNextWindowSize(ImVec2(480, 540), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(760, 110), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("##dp_parks", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; } WrapText();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 wp = ImGui::GetWindowPos(); float ww = ImGui::GetWindowWidth(); const float hh = 36;
    dl->AddRectFilled(wp, ImVec2(wp.x + ww, wp.y + hh), IM_COL32(52, 110, 56, 255), ImGui::GetStyle().WindowRounding, ImDrawFlags_RoundCornersTop);
    const char* title = T(":: Парки ::"); ImVec2 ts = ImGui::CalcTextSize(title);
    dl->AddText(ImVec2(wp.x + (ww - ts.x) / 2, wp.y + (hh - ts.y) / 2), IM_COL32(255, 250, 230, 255), title);
    TitleVersion(true);
    ImGui::SetCursorPos(ImVec2(ww - 32, 6));
    if (ImGui::InvisibleButton("##pclose", ImVec2(24, 24))) g_parkOpen = false;
    ImVec2 c(wp.x + ww - 20, wp.y + 18);
    dl->AddLine(ImVec2(c.x - 6, c.y - 6), ImVec2(c.x + 6, c.y + 6), IM_COL32(255, 240, 220, 230), 2.5f);
    dl->AddLine(ImVec2(c.x - 6, c.y + 6), ImVec2(c.x + 6, c.y - 6), IM_COL32(255, 240, 220, 230), 2.5f);
    ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().WindowPadding.x, hh + 8));
    // the content scrolls in its own region under the drawn header (it slid over the header and the close cross)
    ImGui::BeginChild("##pbody", ImVec2(0, 0)); WrapText();
    bool textTab = false, readyTab = false, plantTab = false;
    // the text mode set from outside (test flag) opens its tab instead of being reset by the tab shown last
    static bool s_lastText = false; const bool forceText = g_parkTextMode && !s_lastText;
    if (ImGui::BeginTabBar("##ptabs")) {
        if (ImGui::BeginTabItem(T("Парк"))) ImGui::EndTabItem();
        if (ImGui::BeginTabItem(T("Надпись из растений"), nullptr, forceText ? ImGuiTabItemFlags_SetSelected : 0)) { textTab = true; ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem(T("Посадка растений"), nullptr, g_plForceTab ? ImGuiTabItemFlags_SetSelected : 0)) { plantTab = true; ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem(T("Готовые парки"))) { readyTab = true; ImGui::EndTabItem(); }
        g_plForceTab = false;
        ImGui::EndTabBar();
    }
    if (readyTab) { ReadyParksUi(); ImGui::EndChild(); ImGui::End(); return; }
    g_plTab = plantTab;
    if (plantTab) {   // the Plants tab: the same picking buttons, then its own settings
        ImGui::TextWrapped("%s", T("Нарисуйте линию, квадрат, круг, многоугольник или закрасьте кистью — растения посадятся полосой, по краю или по всей площади."));
        PlantsToolsUI();
        PlantsTabUI();
        ImGui::EndChild(); ImGui::End(); return;
    }
    if (forceText) textTab = true;
    if (textTab != g_parkTextMode) { g_parkTextMode = textTab; if (g_park.ok) g_parkDirty = true; }
    s_lastText = g_parkTextMode;

    ImGui::TextWrapped("%s", textTab ? T("Отметьте зону — в ней будет высажен текст из деревьев или кустов, без дорожек и украшений.") : T("Отметьте зону парка. Если она задевает рамку района, здания или дороги — зона обрезается по свободной земле, дорожки выводятся к ближайшим улицам и тротуарам."));
    ImGui::BeginDisabled(!eng::Ready());
    const char* names[3] = { T("Прямоугольник"), T("Многоугольник"), T("Кисть") };
    for (int t = 0; t < 3; ++t) {
        if (t) FlowSameLine(118 + 4);
        bool active = g_pick && g_pickPark && g_drawTool == t;
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.43f, 0.22f, 1));
        if (ImGui::Button(active ? T("Отмена") : names[t], ImVec2(118, 0))) { g_pick = !active; g_pickPark = !active; g_drawTool = t; g_pickZone = false; g_draft.clear(); g_brushCells.clear(); }
        if (active) ImGui::PopStyleColor();
    }
    if (g_drawTool == 2 && g_pickPark) {
        ImGui::SetNextItemWidth(FitW(160)); ImGui::SliderFloat(NL(T("радиус кисти, м")), &g_brushR, 10, 150, "%.0f");
        if (g_pick && !g_brushCells.empty()) { FlowSameLine(BtnW(T("Готово"), true)); if (ImGui::SmallButton(T("Готово"))) FinishBrush(); }
    }
    ImGui::EndDisabled();
    bool re = false;
    re |= ImGui::Checkbox(T("обрезать по рамке района"), &g_parkClip);
    if (textTab) re |= ParkTextUI();
    else {
    // each set shown with the game's picture of its main object (tool_<id>.png)
    static const char* kSetIcon[] = { "fountain2", "tree_beech", "fountain3", "monument_statue_big", "tree_poplar", "monument_star", "playground_football", "co_ferris_wheel", "tree_pine" };
    if (void* ic = Icon(kSetIcon[g_parkStyle % 9])) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(26, 26)); FlowSameLine(); }
    ImGui::SetNextItemWidth(FitW(220));
    if (ImGui::BeginCombo(NL(T("набор")), T(kParkStyles[g_parkStyle].name))) {
        for (int k = 0; k < kParkStyleN; ++k) {
            ImGui::PushID(k);
            if (void* ic = Icon(kSetIcon[k % 9])) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(24, 24)); FlowSameLine(); }
            if (ImGui::Selectable(T(kParkStyles[k].name), k == g_parkStyle, 0, ImVec2(0, 24))) { g_parkStyle = k; g_parkStep = kParkStyles[k].step; re = true; }
            ImGui::SetItemTooltip("%s", T(kParkStyles[k].tip));
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::TextWrapped("%s", T(kParkStyles[g_parkStyle].tip));
    ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderFloat(NL(T("шаг дорожек, м")), &g_parkStep, 16, 90, "%.0f");
    ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderInt(NL(T("плотность: деревья, площадки")), &g_parkDensity, 0, 100, "%d %%");
    ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderInt(NL(T("декор: памятники, статуи, фонтаны")), &g_parkDecor, 0, 100, "%d %%");
    {   int maxE = 1;                                   // the most footpath entrances any decoration has
        for (auto& t : catalog::All()) if (IsParkDeco(t.id)) { int n = 0; for (auto& c : t.conns) n += c.kind == 0; maxE = std::max(maxE, n); }
        int v = g_parkLinksPer > 0 ? g_parkLinksPer : maxE;
        ImGui::SetNextItemWidth(FitW(200));
        if (ImGui::SliderInt(NL(T("подключений у объекта")), &v, 1, maxE)) { g_parkLinksPer = v >= maxE ? 0 : v; re = true; }
        ImGui::SetItemTooltip("%s", T("Сколько входов каждого памятника соединить дорожкой: от 1 до всех его точек подключения. Берутся самые короткие подключения внутри парка."));
    }
    if (ImGui::CollapsingHeader(T("Какие памятники и сколько"))) {
        ImGui::TextDisabled("%s", T("Галочка — можно ставить. Число: 0 — сколько решит набор, иначе ровно столько (если поместятся). Фонтаны — только с водой рядом."));
        if (ImGui::SmallButton(T("Все"))) { for (auto& e : g_parkDecoPick) e.second.use = true; re = true; }
        FlowSameLine(); if (ImGui::SmallButton(T("Ни одного"))) { for (auto& t : catalog::All()) if (IsParkDeco(t.id)) g_parkDecoPick[t.id].use = false; re = true; }
        FlowSameLine(); if (ImGui::SmallButton(T("Сбросить##deco"))) { g_parkDecoPick.clear(); re = true; }
        const auto& all = catalog::All();
        for (size_t t = 0; t < all.size(); ++t) {
            if (!IsParkDeco(all[t].id)) continue;
            ImGui::PushID((int)t);
            ParkDecoPick& pk = g_parkDecoPick[all[t].id];
            if (void* ic = Icon(all[t].id)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(28, 28)); FlowSameLine(); }
            re |= ImGui::Checkbox("##use", &pk.use); FlowSameLine();
            ImGui::BeginDisabled(!pk.use);
            ImGui::SetNextItemWidth(90); if (ImGui::InputInt("##n", &pk.count, 1, 5)) { pk.count = std::clamp(pk.count, 0, 50); re = true; }
            ImGui::EndDisabled();
            FlowSameLine(); ImGui::TextUnformatted(all[t].name.c_str());
            ImGui::PopID();
        }
    }
    ImGui::TextUnformatted(T("сид")); FlowSameLine();
    re |= SeedRow("park", g_parkSeedText, sizeof(g_parkSeedText), ParkSeedCompose, ParkSeedParse, g_parkSeed);
    const char* kinds[] = { T("тропа"), T("гравий"), T("асфальт") };
    ImGui::SetNextItemWidth(FitW(200)); ImGui::Combo(NL(T("покрытие дорожек")), &g_parkPathKind, kinds, 3);
    re |= ImGui::Checkbox(T("фонтаны"), &g_parkFount);
    re |= ImGui::Checkbox(T("присоединять к ближайшим дорогам и дорожкам"), &g_parkJoin);
    re |= ImGui::Checkbox(T("отзеркаливать украшения (симметрично)"), &g_parkMirror);
    ImGui::SetItemTooltip("%s", T("Украшения поворачиваются входом к дорожке; напротив такого же через дорожку ставится его зеркальная копия (как «Отзеркалить» в игре) — пара симметрична, дорожки к входам одинаковые."));
    re |= ImGui::Checkbox(T("декоративное покрытие площади"), &g_parkSurface);
    if (g_parkSurface) {
        const char* sk[4] = { T("плитка 1"), T("плитка 2"), T("плитка 3"), T("асфальт") };
        FlowSameLine(); if (void* ic = Icon(kSurfTool[g_parkSurfKind & 3])) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(22, 22)); FlowSameLine(); }
        ImGui::SetNextItemWidth(FitW(140)); re |= ImGui::Combo("##surf", &g_parkSurfKind, sk, 4);
    }
    {   bool turn = false;
        const char* am[2] = { T("по длинной стороне зоны"), T("по улицам рядом") };
        ImGui::SetNextItemWidth(FitW(200)); turn |= ImGui::Combo(NL(T("оси парка")), &g_parkAxis, am, 2);
        ImGui::SetNextItemWidth(FitW(200)); turn |= ImGui::SliderFloat(NL(T("поворот раскладки, °")), &g_parkRot, -90, 90, "%.0f");
        if (turn && g_park.ok && !ImGui::IsMouseDown(0)) { auto o = g_park.outline; SetParkArea(o); }
        else if (turn) g_parkDirty = true;
    }
    {   const char* rk[] = { T("нет"), T("пешеходная дорожка"), T("автомобильная улица") };
        ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::Combo(NL(T("дорога по контуру парка")), &g_parkRing, rk, 3); }
    re |= ParkPlantsUI();
    }
    if (g_park.ok) { FlowSameLine(); ImGui::TextDisabled(g_park.water ? T("водоподстанция рядом есть") : T("нет водоподстанции в 240 м — без фонтанов")); }
    if (re && g_park.ok && !ImGui::IsMouseDown(0)) GenPark();
    else if (re && g_park.ok) g_parkDirty = true;
    if (g_parkDirty && g_park.ok && !ImGui::IsMouseDown(0)) { g_parkDirty = false; auto o = g_park.outline; if (o.size() >= 3) SetParkArea(o); else GenPark(); }
    if (!g_parkNote.empty()) ImGui::TextWrapped("%s", g_parkNote.c_str());
    ImGui::BeginDisabled(!g_park.ok || (g_park.paths.empty() && g_park.trees.empty()) || eng::InstantBusy() || !eng::InstantSupported());
    if (ImGui::Button(T("Построить парк"), ImVec2(220, 0))) ParkBuild();
    ImGui::EndDisabled();
    FlowSameLine(BtnW(T("Сбросить"), false));
    if (ImGui::Button(T("Сбросить"), ImVec2(120, 0))) { g_park = Park(); g_parkNote.clear(); }
    ImGui::EndChild();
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
    ButtonGameIcon(dl, p, sz, "maintab_trees.png", g_parkOpen, IM_COL32(52, 110, 56, 255));
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

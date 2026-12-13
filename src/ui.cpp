// In-game panel: free-form territory outline, house / service / road settings, and the plan preview
// (slopes, levelling, street, stops, footpaths, buildings) drawn over the terrain.
#include "version.h"
#include "route_core.h"
#include <memory>
#include <thread>
#include <map>
#include <set>
#include <queue>
#include "common.h"
#include "imgui.h"
#include "imgui_internal.h"
// Cards follow the panel width (user, 2026-11-29: buttons and text must wrap when the card is narrowed): the next item
// goes to a new line when less than nextW is left on this one, and fixed widths shrink to what the line has.
static inline void FlowSameLine(float nextW = 140.0f) { ImGui::SameLine(); if (ImGui::GetContentRegionAvail().x < nextW) ImGui::NewLine(); }
static inline float FitW(float w) { return std::min(w, std::max(60.0f, ImGui::GetContentRegionAvail().x - 90.0f)); }
static inline float BtnW(const char* label, bool small) { (void)small; return ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2 + 2; }
static inline float CheckW(const char* label) { return ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(label, nullptr, true).x + 2; }
// text in our windows wraps at the window's right edge like on a web page (set per window: Begin resets it)
// a widget label that does not fit beside the widget goes on its own line above it and the widget takes the whole
// width (user, 2026-11-29: narrowing a card hid labels and buttons instead of wrapping them like a web page)
static const char* NL(const char* label) {
    const char* hid = strstr(label, "##");
    float lw = ImGui::CalcTextSize(label, hid).x;
    if (lw <= 0 || ImGui::GetContentRegionAvail().x >= 150.0f + lw + ImGui::GetStyle().ItemInnerSpacing.x) return label;
    ImGui::TextWrapped("%.*s", hid ? (int)(hid - label) : (int)strlen(label), label);
    static char ring[8][160]; static int k = 0; char* b = ring[k++ & 7];
    snprintf(b, 160, "##nl%s", label);
    ImGui::SetNextItemWidth(-FLT_MIN);
    return b;
}
static inline void WrapText() { ImGui::GetCurrentWindow()->DC.TextWrapPos = 0.0f; }
// mod version in the window's title bar, right-aligned just left of the close cross (user, 2026-12-05).
// custom = the mod's own 36 px header band (windows with NoTitleBar), else ImGui's title bar.
static void TitleVersion(bool custom) {
    ImGuiWindow* w = ImGui::GetCurrentWindow();
    ImRect bar = custom ? ImRect(w->Pos, ImVec2(w->Pos.x + w->Size.x, w->Pos.y + 36)) : w->TitleBarRect();
    float closeW = custom ? 40.0f : bar.GetHeight() + 6.0f;
    ImVec2 ts = ImGui::CalcTextSize(DP_VERSION);
    ImDrawList* dl = w->DrawList;
    dl->PushClipRect(bar.Min, bar.Max, false);
    dl->AddText(ImVec2(bar.Max.x - closeW - ts.x, bar.Min.y + (bar.GetHeight() - ts.y) / 2), IM_COL32(255, 236, 210, 170), DP_VERSION);
    dl->PopClipRect();
}
#include <cfloat>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cctype>

namespace {

const float kPi = 3.14159265f;

bool g_open = false;
bool g_pick = false;                // drawing the outline on the map
int  g_pickShape = 0;               // the parks Plants tab: 1 square, 2 circle (centre, then radius), 3 an open line (Enter with 2+ points)
int  g_drawTool = 1;                // 0 rectangle (two corners), 1 polygon (corner by corner), 2 brush (paint the area)
float g_brushR = 30;                // brush radius, m
std::vector<std::pair<int, int>> g_brushCells;   // painted 5 m cells (world grid)
std::vector<V3> g_draft;            // outline points clicked so tooFar

struct Area {
    bool ok = false;
    std::vector<V3> pts;            // world outline
    V3 o{}; float ux = 1, uz = 0, vx = 0, vz = 1;   // local frame
    std::vector<V2> local;
    float minU = 0, maxU = 0, minV = 0, maxV = 0, sqm = 0;
} g_area;
bool  g_alignRoads = true;          // the grid follows roads already in the game
int   g_alignedTo = 0;              // road pieces the grid was aligned to (0 = outline)
float g_angle = 0;                  // extra rotation of the building grid, degrees

std::vector<char> g_houseSel;       // per catalog index
std::vector<int> g_houseShare;      // per catalog index: weight of the type among the houses
int   g_stopKind = 0;               // index into kStopIds
const char* const kStopIds[] = { "busstop", "busstop_t", "muddy_busstop", "road_busstation_small", "road_busstation", "tram_stop_small", "tram_stop_big", "" };
const int kStopCount = 8;
bool  g_crossRoad = false;          // a second street across the first one
int   g_roadKind = 2;               // street surface for instant building: 0 gravel, 1 asphalt
int   g_pathKind = 1;               // footpath: 0 dirt trail, 1 gravel, 2 asphalt
// infrastructure tool choices kept in DistrictPlanner.settings.txt (see SettingsSave)
bool  g_infParallel = false;        // a second road / track beside the route
float g_infRailParDist = 6.0f;     // a railway's second track: axis to axis, m (separate from the road's, 2026-12-11)
float g_infRailMinR = 100.0f;      // a railway's least turning radius (axis of the track; trains and wagons are longer than lorries), m - the road's comes from the mode (user 2026-12-14)
float g_infParallelDist = 22.0f;    // axis to axis, m. 22 m by default: closer than that the game refuses the second line next to every joint / bend of the first (in game 2026-12-01: 11-18 m refused beside two-piece lines, 22 m+ built 39/40); 10-14 m stands only for lone straight pieces side by side
bool  g_infUnifiedBed = true;       // the parallel lines: one height and one flat bed under both (user 2026-12-12)
int   g_infStationsCfg = -1;        // test override of "stations in intermediate points" (-1 = panel)
bool  g_infOpposite = false;        // the parallel line drawn from the far end (one-way: traffic the other way)
void SettingsSave(); void SettingsLoad(); extern float g_zoneNorm[6]; extern int g_zoneLayers; extern float g_drawRoadW;
std::vector<ServiceRule> g_services = {     // labels are translated with T() where shown
    { "SHOP",          "Магазин",                true,  2000, -1, nullptr, 0.25f, "shop_prior,shop_beta,shop_lipa,shop_mier" },   // full assortment only
    { "PUB",           "Пивная",                 true,  3000, -1, "pub", 0.10f, "pub" },
    { "KINDERGARTEN",  "Детский сад",            true,  2500, -1, nullptr, 0.10f, "" },   // ~10 % of residents are pre-school children; places = workers x CITIZEN_ABLE_SERVE (kindergarten 10 x 10)
    { "SCHOOL",        "Школа",                  true,  3000, -1, nullptr, 0.12f, "" },   // ~12 % school children; school 10 x 12 = 120 places
    { "UNIVERSITY",    "Университет",            true,  6000, -1, "university_technical" },
    { "KINO",          "Кинотеатр / культура",   true,  5000, -1, "kino", 0.10f, "kino,kino_druzba" },
    { "SPORT",         "Спорт: футбольное поле", true,  3000, -1, "playground_football" },
    { "SPORT",         "Спорт: теннис",          false, 2500, -1, "playground_tenis2" },  // off: the user asked for no tennis courts (2026-11-29); the small court - the big one is not in the game's menu
    { "SPORT",         "Спорт: крытый зал",      false, 5000, -1, "DLC3_sports_hall" },   // indoor, works in winter (DLC3)
    { "ATTRACTION",    "Бассейн / пляж",         false, 8000, -1, "co_swimmingpool" },
    { "MONUMENT",      "Памятник",               true,  4000, -1, "monument_statue_small" },
    { "MONUMENT",      "Фонтан",                 true,  3000, -1, "fountain1" },
    { "ATTRACTION",    "Парк / аттракцион",      true,  4000, -1, "co_chamomile" },
    { "CITYHALL",      "Горком",                 true,  100000, -1, "cityhall" },
    { "FIRESTATION",   "Пожарная часть",         true,  10000, -1 },
    { "POLICE_STATION","Милиция",                true,  8000, -1, "police_small" },
    { "SECRET_POLICE", "КГБ",                    true,  100000, -1 },
    { "PRISON",        "Тюрьма",                 false, 100000, -1 },
    { "COURT_HOUSE",   "Суд",                    false, 100000, -1, "court_small" },
    { "HOSPITAL",      "Больница",               true,  10000, -1 },
    { "GAS_STATION",   "Автозаправка",           false, 8000, -1, "gas_station" },
    { "PARKING",       "Парковка",               false, 3000, -1, "parking_small" },
    { "CHURCH",        "Церковь",                false, 8000, -1 },
};
int   g_population = 1000;
bool  g_cornerSections = true;     // perimeter blocks: L-shaped sections in the block corners
static ImVec2 PixelSize() { const ImGuiIO& io = ImGui::GetIO(); return ImVec2(io.DisplaySize.x * io.DisplayFramebufferScale.x, io.DisplaySize.y * io.DisplayFramebufferScale.y); }
int   g_uiScalePct = 0;             // interface size in percent, 0: by the screen height
int   g_popMode = 0;                // 0 the number is all residents, 1 the free ones (district service workers x 3.1 added)
extern PlanResult g_plan;
// residents the plan is made for: with "free" the district's own service jobs x 3.1 (round the clock) come on top -
// their share of the residents taken from the last plan (8 % before the first)
int EffPopulation() {
    if (g_popMode == 0) return g_population;
    float share = g_plan.capacity > 0 ? std::min(0.25f, g_plan.jobs * 3.1f / g_plan.capacity) : 0.08f * 3.1f;
    return (int)(g_population / std::max(0.5f, 1.0f - share));
}
float g_gap = 8.0f;
int   g_density = 90;               // 0..100: gaps between buildings and rows
std::vector<std::vector<V2>> g_extPaths, g_extRoadsL;
// Occupancy and terrain heights of the area on a 3 m grid, read from the game once per outline (or on "rebuild"):
// a plan then needs no engine calls, which made every rebuild freeze the game for seconds.
struct Raster {
    bool valid = false; float u0 = 0, v0 = 0, cell = 3; int W = 0, H = 0;
    std::vector<unsigned char> occ; std::vector<float> h;
    int Idx(float u, float v) const { int i = (int)((u - u0) / cell), j = (int)((v - v0) / cell); return i < 0 || j < 0 || i >= W || j >= H ? -1 : j * W + i; }
    bool Occ(float u, float v) const { int k = Idx(u, v); return k >= 0 && occ[k]; }
    float Height(float u, float v) const {
        float fx = (u - u0) / cell - 0.5f, fy = (v - v0) / cell - 0.5f;
        int i = std::clamp((int)floorf(fx), 0, std::max(0, W - 2)), j = std::clamp((int)floorf(fy), 0, std::max(0, H - 2));
        if (W < 2 || H < 2) return h.empty() ? 0 : h[0];
        float tx = std::clamp(fx - i, 0.0f, 1.0f), ty = std::clamp(fy - j, 0.0f, 1.0f);
        float a = h[j * W + i] + (h[j * W + i + 1] - h[j * W + i]) * tx, b = h[(j + 1) * W + i] + (h[(j + 1) * W + i + 1] - h[(j + 1) * W + i]) * tx;
        return a + (b - a) * ty;
    }
} g_rast;   // footpaths / roads already in the game (local frame)   // footpaths already in the game (local frame)
bool  g_cutAtTrails = false;       // cut streets at game trails they cross (tested v0.38.0: does not help, the game still refuses)
bool  g_ringRoad = false;
int   g_ringCorners = 0;            // 0 soft corners (arcs), 1 crossings with stubs
bool  g_boiler = false;             // heating: own boiler house instead of relying on an outside source           // street round the outline
int   g_layout = 0;                 // 0 auto, 1 village / suburb, 2 microdistricts, 3 parallel strips
bool  g_autoHouse = true;          // the house ticked by default; the first manual tick replaces it
bool  g_fillAll = false;   // no empty corners: houses until nothing fits
unsigned g_houseSeed = 0;  // H-<n>: 0 = the plain order, any other number shuffles which house stands where
char  g_houseSeedText[32] = "";
bool  g_houseMirror = false;        // mirror every other house (chosen by the seed)
int   g_houseTilt = 0;              // turn houses by up to this many degrees
// H-<n>, or H-<n>-<mirror 0/1>-<tilt deg> when the variety options are on
void HouseSeedCompose() {
    if (!g_houseMirror && !g_houseTilt) snprintf(g_houseSeedText, sizeof(g_houseSeedText), "H-%u", g_houseSeed);
    else snprintf(g_houseSeedText, sizeof(g_houseSeedText), "H-%u-%d-%d", g_houseSeed, g_houseMirror ? 1 : 0, g_houseTilt);
}
bool HouseSeedParse(const char* s) {
    unsigned n; int m = 0, t = 0;
    int k = sscanf(s, " H-%u-%d-%d", &n, &m, &t);
    if (k < 1) return false;
    g_houseSeed = n; g_houseMirror = k >= 3 && m != 0; g_houseTilt = k >= 3 ? std::clamp(t, 0, 5) : 0;
    return true;
}
// A copyable seed (user, 2026-11-28: "each park its own seed, to copy it; the same for housing"): the text field
// (Enter applies), copy, paste and "another variant". Returns true when the seed changed.
bool SeedRow(const char* id, char* buf, int n, void (*compose)(), bool (*parse)(const char*), unsigned& num) {
    static ImGuiID editing = 0;
    ImGui::PushID(id);
    ImGuiID me = ImGui::GetID("##seed");
    if (editing != me) compose();
    bool ch = false;
    ImGui::SetNextItemWidth(FitW(150));
    if (ImGui::InputText("##seed", buf, (size_t)n, ImGuiInputTextFlags_EnterReturnsTrue)) ch = parse(buf);
    if (ImGui::IsItemActive()) editing = me; else if (editing == me) editing = 0;
    ImGui::SetItemTooltip("%s", T("Сид: та же строка на том же участке даёт тот же результат. Впишите и нажмите Enter."));
    FlowSameLine(BtnW(T("Копировать"), true)); if (ImGui::SmallButton(T("Копировать"))) ImGui::SetClipboardText(buf);
    FlowSameLine(BtnW(T("Вставить"), true));
    if (ImGui::SmallButton(T("Вставить"))) { const char* c = ImGui::GetClipboardText(); if (c && parse(c)) ch = true; }
    FlowSameLine(BtnW(T("Другой вариант"), true));
    if (ImGui::SmallButton(T("Другой вариант"))) { num = (num * 1103515245u + 12345u + GetTickCount()) % 99991u + 1; ch = true; }
    ImGui::PopID();
    if (ch) compose();
    return ch;
}
int   g_roadType = 1;
float g_roadV = 0;
std::vector<float> g_stops;
float g_walk = 400.0f, g_maxDiff = 5.0f;
// utilities: water, sewage, heating, power
const char* const kUtilName[4] = { "Вода", "Канализация", "Отопление", "Электричество" };
const char* const kUtilNode[4] = { "водораспределитель", "канализационная станция", "тепловой пункт", "трансформатор" };
const char* const kUtilUnit[4] = { "ед. бака", "ед. бака", "ед. бака", "МВт" };
const ImU32 kUtilCol[4] = { IM_COL32(70, 150, 255, 255), IM_COL32(165, 110, 55, 255), IM_COL32(245, 85, 60, 255), IM_COL32(250, 220, 60, 255) };
bool  g_utilShow[4] = { false, false, false, false };
bool  g_utilExisting[4] = { true, true, true, true };    // node buildings already standing nearby serve the district
float g_polA = 0, g_polB = 0; bool g_polOk = false;   // worst air pollution cell under the district (game grid)
int   g_rebuilds = 0; char g_rebuildNote[96] = "";
bool  g_utilBuild[4] = { false, false, false, false };   // the network goes into the plan and gets built
bool  g_powerUnder = false;                               // medium-voltage lines as underground cable
float g_utilRadius[4] = { 250, 250, 380, 250 };   // the game links a building to a node closer than this (2D distance; SOVIET64.exe 0x441340, 0x441600, 0x440d90, 0x4406d0)
bool  g_powerTrafo = true;
bool  g_utilChain = true;       // switches and pipes between the nodes of one network
float g_utilNorm[4] = { 0.12f, 0.12f, 0.7f, 0.002f };  // per resident; heat and power read from the game (brick house: 35 tank units, 0.1 MW for 50), water and sewage are guesses
std::vector<std::vector<V3>> g_utilLines[4];
std::vector<V3> g_utilPts[4];
float g_buildRotSign = -1.0f;       // sign between the plan angle and the game cursor rotation
float g_streetGap = 250.0f;        // parallel streets every N metres, 0 = off
bool  g_showSlope = true, g_showLevel = false;
bool  g_dirty = true, g_areaChanged = false, g_inited = false;
// After a build the plan stays as it was built: a fresh plan over the finished district put houses into the gaps
// between the new buildings and the overlay showed buildings that were never meant (user, 2026-11-29). A new plan
// comes only from "Пересобрать план" or a new area.
bool  g_planBuilt = false;
bool  g_courtyards = false;   // village: streets further apart, a footpath in the middle of each block, houses facing it
char  g_filter[64] = "";
int   g_dragStop = -1, g_hoverStop = -1;
bool  g_autoStops = true;           // add stops and spread them evenly until every house is within walking distance

PlanResult g_plan;
struct Quad { V3 g[4]; V3 mid; float pad, h; int type; bool tooFar; };
struct Cell { V3 c[4]; ImU32 col; };
std::vector<Quad> g_quads;
std::vector<Cell> g_slope, g_roadQuads;
std::vector<std::vector<V3>> g_lines, g_outline;
std::vector<V3> g_stopPts, g_crossPts, g_pedPts, g_roadPts, g_gapPts, g_allPed, g_allRoad;   // gap: an entrance not joined to the street after a build
std::vector<std::pair<V3, V3>> g_gapTried; // repair links already tried in this build (the game refused them)
std::vector<std::pair<V3, V3>> g_gapFix;   // entrance -> nearest point of the street's footpath net
std::vector<std::vector<V3>> g_driveLines;
int   g_lineMode = 2;               // unused: the game only accepts press-drag-release               // how the game's line tool is driven: 0 two clicks a piece, 1 chain, 2 hold and drag

// ---------- geometry helpers ----------
V2 Turn2(int rot, float x, float z) {   // the planner's quarter turn (model X along +u, +v, -u, -v)
    switch (rot & 3) { case 0: return { x, z }; case 1: return { -z, x }; case 2: return { -x, -z }; default: return { z, -x }; }
}
V3 LocalToWorld(const Area& a, float u, float v, float lift = 0.3f) {
    V3 p{ a.o.x + a.ux * u + a.vx * v, 0, a.o.z + a.uz * u + a.vz * v };
    p.y = eng::TerrainHeight(p.x, p.z) + lift;
    return p;
}
V2 WorldToLocal(const Area& a, const V3& p) {
    float dx = p.x - a.o.x, dz = p.z - a.o.z;
    return { dx * a.ux + dz * a.uz, dx * a.vx + dz * a.vz };
}
std::vector<V3> Sample(const Area& a, float u1, float v1, float u2, float v2, float step = 10.0f) {
    float len = sqrtf((u2 - u1) * (u2 - u1) + (v2 - v1) * (v2 - v1));
    int n = std::max(1, (int)(len / step));
    std::vector<V3> pts;
    for (int i = 0; i <= n; ++i) { float t = (float)i / n; pts.push_back(LocalToWorld(a, u1 + (u2 - u1) * t, v1 + (v2 - v1) * t)); }
    return pts;
}

// Local frame along the longest edge (plus the user's rotation); also resets the street to the middle.
void BuildFrame(Area& a, bool resetRoad) {
    size_t n = a.pts.size(), best = 0; float bestLen = -1;
    for (size_t i = 0; i < n; ++i) {
        const V3& p = a.pts[i]; const V3& q = a.pts[(i + 1) % n];
        float len = (q.x - p.x) * (q.x - p.x) + (q.z - p.z) * (q.z - p.z);
        if (len > bestLen) { bestLen = len; best = i; }
    }
    const V3& p = a.pts[best]; const V3& q = a.pts[(best + 1) % n];
    float ang = atan2f(q.z - p.z, q.x - p.x);
    // game roads inside the outline (or up to 40 m from it): the grid takes their main direction, the street their line
    std::vector<std::pair<V3, V3>> segs;
    if (g_alignRoads) {
        std::vector<std::vector<V3>> lines; eng::ListNetLines(0xf7a0, lines);
        Area probe = a; probe.ux = 1; probe.uz = 0; probe.vx = 0; probe.vz = 1; probe.o = a.pts[0];
        std::vector<V2> poly; for (auto& w : a.pts) poly.push_back(WorldToLocal(probe, w));
        auto inside = [&](const V3& w) {
            V2 l = WorldToLocal(probe, w);
            if (PolyContains(poly, l.u, l.v)) return true;
            for (size_t i = 0; i < poly.size(); ++i) {
                const V2& x = poly[i]; const V2& y = poly[(i + 1) % poly.size()];
                float du = y.u - x.u, dv = y.v - x.v, l2 = du * du + dv * dv;
                float t = l2 > 0 ? std::clamp(((l.u - x.u) * du + (l.v - x.v) * dv) / l2, 0.0f, 1.0f) : 0.0f;
                float eu = x.u + du * t - l.u, ev = x.v + dv * t - l.v;
                if (eu * eu + ev * ev < 1600) return true;
            }
            return false;
        };
        for (auto& L : lines) for (size_t k = 0; k + 1 < L.size(); ++k)
            if (inside(L[k]) || inside(L[k + 1])) segs.push_back({ L[k], L[k + 1] });
        double c = 0, sn = 0, total = 0;     // mean of 4 x angle: directions 90 degrees apart count as one grid
        for (auto& sg : segs) {
            float dx = sg.second.x - sg.first.x, dz = sg.second.z - sg.first.z, len = sqrtf(dx * dx + dz * dz);
            float t = 4 * atan2f(dz, dx); c += len * cos(t); sn += len * sin(t); total += len;
        }
        if (total > 60 && sqrt(c * c + sn * sn) > 0.35 * total) {
            float road = (float)atan2(sn, c) / 4;
            float d = remainderf(road - ang, kPi / 2);     // the grid axis nearest to the outline's long side
            ang += d;
            g_alignedTo = (int)segs.size();
        } else g_alignedTo = 0;
    } else g_alignedTo = 0;
    ang += g_angle * kPi / 180.0f;
    a.ux = cosf(ang); a.uz = sinf(ang); a.vx = -a.uz; a.vz = a.ux; a.o = a.pts[0];
    a.local.clear();
    a.minU = a.minV = 1e9f; a.maxU = a.maxV = -1e9f;
    for (auto& w : a.pts) {
        V2 l = WorldToLocal(a, w); a.local.push_back(l);
        a.minU = std::min(a.minU, l.u); a.maxU = std::max(a.maxU, l.u); a.minV = std::min(a.minV, l.v); a.maxV = std::max(a.maxV, l.v);
    }
    float s = 0;
    for (size_t i = 0; i < n; ++i) { const V2& x = a.local[i]; const V2& y = a.local[(i + 1) % n]; s += x.u * y.v - y.u * x.v; }
    a.sqm = fabsf(s) / 2;
    if (resetRoad) {
        g_roadV = (a.minV + a.maxV) / 2;
        if (g_alignedTo) {     // the main street goes along the longest game road parallel to the grid
            std::map<int, float> byV; std::map<int, float> sumV;
            for (auto& sg : segs) {
                V2 x = WorldToLocal(a, sg.first), y = WorldToLocal(a, sg.second);
                float du = y.u - x.u, dv = y.v - x.v, len = sqrtf(du * du + dv * dv);
                if (len < 1 || fabsf(dv) > 0.18f * len) continue;
                float v = (x.v + y.v) / 2;
                if (v < a.minV + 15 || v > a.maxV - 15) continue;
                int key = (int)floorf(v / 12); byV[key] += len; sumV[key] += len * v;
            }
            float best = 0; int bk = 0;
            for (auto& kv : byV) if (kv.second > best) { best = kv.second; bk = kv.first; }
            if (best > 60) g_roadV = sumV[bk] / best;
        }
        float L, R;
        g_stops.assign(1, PolyScan(a.local, g_roadV, L, R) ? (L + R) / 2 : (a.minU + a.maxU) / 2);
    }
}

void SetIndArea(const std::vector<V3>& pts); extern bool g_pickInd;
void ReadyDistrictsUi(); void ReadyParksUi(); void ReadyIndustryUi(); void StampTick();   // presets.inl
bool g_pickPark = false;             // the outline being drawn is a park zone (parks.inl)
void SetParkArea(const std::vector<V3>& pts);
void SetZoneArea(const std::vector<V3>& pts); extern bool g_pickZone, g_zoneSelectTab, g_zoneOpen; void ZoneWindow(); void ZonePanel(); void DrawZone();
void SetDelArea(const std::vector<V3>& pts); extern bool g_pickDel, g_delOpen; void DeleteWindow(); void DrawDelete(); void DeleteTick();
void SetArea(const std::vector<V3>& pts) {
    if (g_pickDel) { g_pickDel = false; SetDelArea(pts); return; }
    if (g_pickZone) { g_pickZone = false; SetZoneArea(pts); return; }
    if (g_pickPark) { g_pickPark = false; SetParkArea(pts); return; }
    if (g_pickInd) { g_pickInd = false; SetIndArea(pts); return; }
    g_area = Area(); g_area.pts = pts; g_area.ok = true; g_planBuilt = false;
    BuildFrame(g_area, true);
    g_dirty = g_areaChanged = true;
}

void InitDefaults() {
    const auto& all = catalog::All();
    g_houseSel.assign(all.size(), 0);
    g_houseShare.assign(all.size(), 50);
    bool any = false;
    for (size_t i = 0; i < all.size(); ++i) if (all[i].id == "hrusevka") { g_houseSel[i] = 1; any = true; }
    for (size_t i = 0; i < all.size() && !any; ++i) if (all[i].category == "LIVING" && all[i].capacity > 0) { g_houseSel[i] = 1; any = true; }
    for (auto& s : g_services) {
        float best = 1e9f;
        if (s.prefer) for (size_t i = 0; i < all.size(); ++i) if (all[i].id == s.prefer && all[i].category == s.category) { s.typeIndex = (int)i; best = -1; }
        if (best < 0) continue;
        for (size_t i = 0; i < all.size(); ++i) {
            if (all[i].category != s.category) continue;
            float area = all[i].sx * all[i].sz;
            if (area < best) { best = area; s.typeIndex = (int)i; }
        }
        if (s.typeIndex < 0) s.enabled = false;
    }
    g_inited = true;
    SettingsLoad();
}

// Sports grounds (user, 2026-11-29): open (football pitch), indoor (sports hall / swimming pool - they work in winter)
// or mixed. Tennis stays off unless ticked by hand in "Services".
int g_sportMode = 0;                // 0 open, 1 indoor, 2 mixed
void ApplySportMode() {
    for (auto& s : g_services) {
        if (!s.prefer) continue;
        std::string p = s.prefer;
        // open: football pitches; indoor: one sports hall (the pool only when there is no hall - DLC3); mixed: a hall
        // and two pitches (user, 2026-11-29: "one indoor hall and a couple of pitches would do, not that much sport")
        bool hall = false; for (auto& q : g_services) if (q.prefer && std::string(q.prefer) == "DLC3_sports_hall" && q.typeIndex >= 0) hall = true;
        if (p == "playground_football") { s.enabled = g_sportMode != 1 && s.typeIndex >= 0; s.minCount = g_sportMode == 2 ? 2 : 1; }
        else if (p == "DLC3_sports_hall") s.enabled = g_sportMode != 0 && s.typeIndex >= 0;
        else if (p == "co_swimmingpool") s.enabled = g_sportMode != 0 && !hall && s.typeIndex >= 0;
    }
    g_dirty = true;
}
bool SportModeCombo() {
    const char* modes[3] = { T("открытые площадки"), T("крытые (работают зимой)"), T("вперемешку") };
    ImGui::SetNextItemWidth(std::min(260.0f, ImGui::GetContentRegionAvail().x * 0.6f));
    if (!ImGui::Combo(NL(T("спорт")), &g_sportMode, modes, 3)) return false;
    ApplySportMode(); SettingsSave(); return true;
}

// Player choices kept between game sessions: DistrictPlanner.settings.txt, "key value" lines.
static void InfSettingsWrite(FILE* f); static bool InfSettingsRead(const std::string& key, float v);   // (transport.inl: the route's kinds and switches)
void SettingsSave() {
    FILE* f = _wfopen((GameDir() + L"DistrictPlanner.settings.txt").c_str(), L"w");
    if (!f) return;
    fprintf(f, "sportMode %d\ninfParallel %d\ninfParallelDist %.1f\ninfUnifiedBed %d\ninfOpposite %d\n", g_sportMode, (int)g_infParallel, g_infParallelDist, (int)g_infUnifiedBed, (int)g_infOpposite);
    fprintf(f, "infRailParDist %.1f\ninfRailMinR %.0f\n", g_infRailParDist, g_infRailMinR);
    for (int i = 0; i < 6; ++i) fprintf(f, "zoneNorm%d %.3f\n", i, g_zoneNorm[i]);
    fprintf(f, "zoneLayers %d\nroadDrawW %.1f\n", g_zoneLayers, g_drawRoadW);
    fprintf(f, "zoneTrees %d\n", (g_zoneLayers >> 11) & 1);   // the trees layer (bit 11) apart: older settings files have no such bit
    fprintf(f, "lang %d\n", i18n::lang);
    fprintf(f, "popmode %d\n", g_popMode);
    fprintf(f, "uiScale %d\n", g_uiScalePct);
    InfSettingsWrite(f);
    fclose(f);
}
void SettingsLoad() {
    FILE* f = _wfopen((GameDir() + L"DistrictPlanner.settings.txt").c_str(), L"r");
    if (!f) return;
    char k[64]; float v;
    while (fscanf(f, "%63s %f", k, &v) == 2) {
        std::string key = k;
        if (key == "sportMode") g_sportMode = std::clamp((int)v, 0, 2);
        else if (key == "infParallel") g_infParallel = v != 0;
        else if (key == "infParallelDist") g_infParallelDist = std::clamp(v, 12.0f, 200.0f);
        else if (key == "infRailParDist") g_infRailParDist = std::clamp(v, 6.0f, 100.0f);
        else if (key == "infRailMinR") g_infRailMinR = std::clamp(v, 40.0f, 400.0f);
        else if (key == "infUnifiedBed") g_infUnifiedBed = v != 0;
        else if (key == "infOpposite") g_infOpposite = v != 0;
        else if (InfSettingsRead(key, v)) {}
        else if (key == "lang") i18n::SetLang((int)v);   // the old "english 0/1" key is ignored: English is the default (user, 2026-12-05)
        else if (key == "zoneLayers") g_zoneLayers = ((int)v & ~(1 << 11)) | (g_zoneLayers & (1 << 11));
        else if (key == "zoneTrees") g_zoneLayers = v != 0 ? g_zoneLayers | (1 << 11) : g_zoneLayers & ~(1 << 11);
        else if (key == "roadDrawW") g_drawRoadW = std::clamp(v, 6.0f, 20.0f);
        else if (key == "popmode") g_popMode = std::clamp((int)v, 0, 1);
        else if (key == "uiScale") g_uiScalePct = v > 0 ? std::clamp((int)v, 75, 200) : 0;
        else if (key == "infStations") g_infStationsCfg = (int)v;   // test only: 0 / 1 overrides the panel switch
        else if (key.size() == 9 && key.rfind("zoneNorm", 0) == 0 && key[8] >= '0' && key[8] <= '5') g_zoneNorm[key[8] - '0'] = std::clamp(v, 0.0f, 10.0f);
    }
    fclose(f);
    ApplySportMode();
}

// Steep ground inside the outline: orange above 12 %, red above 25 %.
void RebuildSlope() {
    g_slope.clear();
    if (!g_area.ok) return;
    const Area& a = g_area;
    float step = std::clamp(sqrtf((a.maxU - a.minU) * (a.maxV - a.minV)) / 55.0f, 6.0f, 30.0f);
    for (float v = a.minV; v < a.maxV; v += step)
        for (float u = a.minU; u < a.maxU; u += step) {
            if (!PolyContains(a.local, u + step / 2, v + step / 2)) continue;
            Cell c;
            c.c[0] = LocalToWorld(a, u, v, 0.2f); c.c[1] = LocalToWorld(a, u + step, v, 0.2f);
            c.c[2] = LocalToWorld(a, u + step, v + step, 0.2f); c.c[3] = LocalToWorld(a, u, v + step, 0.2f);
            float lo = 1e9f, hi = -1e9f;
            for (auto& p : c.c) { lo = std::min(lo, p.y); hi = std::max(hi, p.y); }
            V3 mid = LocalToWorld(a, u + step / 2, v + step / 2, 0.2f);
            if (eng::Occupied(mid.x, mid.z)) { c.col = IM_COL32(150, 60, 220, 120); g_slope.push_back(c); continue; }   // existing buildings
            float slope = (hi - lo) / step;
            if (slope < 0.12f) continue;
            c.col = slope > 0.25f ? IM_COL32(230, 40, 30, 95) : IM_COL32(255, 150, 30, 70);
            g_slope.push_back(c);
        }
}

// Automatic house choice for the population typed in: the smallest kind of house whose estimated count on this area
// still houses everybody (so a village gets cottages, a small plot for many people gets towers), plus the next smaller
// kind for a third of the houses where both fit, so the streets are not all alike. Student dormitories are left out.
std::string g_autoNote;
void AutoHouses(const Area& a, PlanInput& in) {
    const auto& all = catalog::All();
    std::vector<int> c;
    for (size_t i = 0; i < all.size(); ++i) {
        const BuildingType& b = all[i];
        if (b.category != "LIVING" || b.capacity <= 0) continue;
        if (b.dlc) continue;       // regional DLC houses (Arab, Siberian...) only when picked by hand: auto pick took them
                                   // for their small capacity and the plan held 276 of 600 residents (2026-11-29)
        if (b.id.find("universit") != std::string::npos || b.id.find("dorm") != std::string::npos || b.id.find("student") != std::string::npos) continue;
        bool ped = false; for (auto& k : b.conns) if (k.kind == 0) ped = true;
        if (ped) c.push_back((int)i);
    }
    std::sort(c.begin(), c.end(), [&](int x, int y) { return all[x].capacity < all[y].capacity; });
    float usable = a.sqm * 0.30f;          // streets, yards and services take the rest (measured on test plans)
    // a town, not a village (user, 2026-11-29: almost the whole map selected for 20 000 people gave cottages on 296 ha
    // and a plan that never finished): from 10 000 residents the houses are picked for the area a town of blocks of
    // flats needs (~400 residents per ha), the planner then uses only that part of the selection
    // (user, later the same day: "with that much room use smaller houses, not only towers"): ~200 residents per ha -
    // mid-rise blocks of flats, at least 30 per house so the plan stays microdistricts (a village of cottages on
    // ~300 ha takes many minutes)
    if (EffPopulation() >= 10000) {
        usable = std::min(usable, EffPopulation() / 200.0f * 10000 * 0.30f);
        c.erase(std::remove_if(c.begin(), c.end(), [&](int t) { return all[t].capacity < 30; }), c.end());
    }
    int pick = -1;
    for (int t : c) {
        const BuildingType& b = all[t];
        float per = (b.sx + 4) * (b.sz + 12);
        if (usable / per * b.capacity >= EffPopulation() * 1.05f) { pick = t; break; }
    }
    if (pick < 0 && !c.empty()) pick = c.back();
    g_autoNote.clear();
    if (pick < 0) return;
    in.houseTypes.push_back(pick); in.houseWeights.push_back(2);
    g_autoNote = all[pick].name;
    auto at = std::find(c.begin(), c.end(), pick);
    // graded mix (user, 2026-11-29: "not three 200-storey towers - small houses at the edges, houses with courtyards
    // nearer the centre and along the main street"): the planner fills the streets from the main street outwards with
    // the biggest houses first, so a smaller kind ends up at the edges and a bigger kind (1.8-4x, at most 240
    // residents) in the middle
    if (at != c.begin()) {
        int smaller = -1;
        for (auto it2 = at; it2 != c.begin();) { --it2; if (all[*it2].capacity * 3 >= all[pick].capacity && all[*it2].capacity < all[pick].capacity) { smaller = *it2; break; } }
        if (smaller >= 0) { in.houseTypes.push_back(smaller); in.houseWeights.push_back(2); g_autoNote += " + " + all[smaller].name; }
    }
    int bigger = -1;
    for (auto it2 = at + 1; it2 != c.end(); ++it2) {
        int cp = all[*it2].capacity;
        // ... and a lot that fits the same rows (a brick block among village cottages broke the rows: village 484 of 600
        // residents, 21 buildings left out, 2026-11-29)
        bool fitsRows = all[*it2].sz <= all[pick].sz * 1.6f && all[*it2].sx <= all[pick].sx * 2.2f;
        if (fitsRows && cp >= all[pick].capacity * 1.8f && cp <= all[pick].capacity * 4 && cp <= 240) bigger = *it2;   // the largest in range
    }
    if (bigger >= 0) { in.houseTypes.push_back(bigger); in.houseWeights.push_back(1); g_autoNote += " + " + all[bigger].name; }

}

void BuildRaster(const Area& a, const std::vector<std::vector<V2>>& roads) {
    DWORD t0 = GetTickCount();
    Raster& r = g_rast;
    r.u0 = a.minU - 60; r.v0 = a.minV - 60;
    r.W = (int)((a.maxU - a.minU + 120) / r.cell) + 1; r.H = (int)((a.maxV - a.minV + 120) / r.cell) + 1;
    r.occ.assign((size_t)r.W * r.H, 0); r.h.assign((size_t)r.W * r.H, 0);
    for (int j = 0; j < r.H; ++j) for (int i = 0; i < r.W; ++i) {
        float u = r.u0 + (i + 0.5f) * r.cell, v = r.v0 + (j + 0.5f) * r.cell;
        float x = a.o.x + a.ux * u + a.vx * v, z = a.o.z + a.uz * u + a.vz * v;
        r.h[(size_t)j * r.W + i] = eng::TerrainHeight(x, z);
        if (eng::Occupied(x, z)) r.occ[(size_t)j * r.W + i] = 1;
    }
    auto stamp = [&](const std::vector<std::vector<V2>>& set, float rad) {
        for (auto& L : set) for (size_t k = 0; k + 1 < L.size(); ++k) {
            const V2 &p = L[k], &q = L[k + 1];
            float lo_u = std::min(p.u, q.u) - rad, hi_u = std::max(p.u, q.u) + rad, lo_v = std::min(p.v, q.v) - rad, hi_v = std::max(p.v, q.v) + rad;
            if (hi_u < r.u0 || lo_v > r.v0 + r.H * r.cell || hi_v < r.v0 || lo_u > r.u0 + r.W * r.cell) continue;
            int i0 = std::max(0, (int)((lo_u - r.u0) / r.cell)), i1 = std::min(r.W - 1, (int)((hi_u - r.u0) / r.cell));
            int j0 = std::max(0, (int)((lo_v - r.v0) / r.cell)), j1 = std::min(r.H - 1, (int)((hi_v - r.v0) / r.cell));
            float du = q.u - p.u, dv = q.v - p.v, l2 = du * du + dv * dv;
            for (int j = j0; j <= j1; ++j) for (int i = i0; i <= i1; ++i) {
                float u = r.u0 + (i + 0.5f) * r.cell, v = r.v0 + (j + 0.5f) * r.cell;
                float t = l2 > 0 ? std::clamp(((u - p.u) * du + (v - p.v) * dv) / l2, 0.0f, 1.0f) : 0.0f;
                float eu = p.u + du * t - u, ev = p.v + dv * t - v;
                if (eu * eu + ev * ev < rad * rad) r.occ[(size_t)j * r.W + i] = 1;
            }
        }
    };
    stamp(roads, 7.0f); stamp(g_extPaths, 4.0f);
    r.valid = true;
    Log("raster: %d x %d cells in %u ms", r.W, r.H, (unsigned)(GetTickCount() - t0));
}

// The plan is computed on a worker thread (user, 2026-11-29: a 2 x 2 km district froze the game - one MakePlan took
// ~2 min offline and ran inside the game's frame). RegenStart (game thread) reads the game - raster, standing
// buildings, lines - and starts the worker; RegenPoll takes the result in a later frame and builds the drawing data.
// MakePlan reads only its PlanInput (services copied), the catalogue and g_rast, which is not rebuilt while it runs.
static PlanInput g_planIn; static PlanResult g_planNext; static std::vector<ServiceRule> g_planSvc;
static volatile LONG g_planDone = 0; bool g_planBusy = false; static DWORD g_planT0 = 0;
static void PlanWorkerBody() { g_planNext = MakePlan(g_planIn); }
static void PlanWorkerClear() { g_planNext = PlanResult(); }
static DWORD WINAPI PlanWorker(void*) {
    __try { PlanWorkerBody(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { Log("plan: FAULT %08lx in the planner thread - plan left empty", GetExceptionCode()); PlanWorkerClear(); }
    InterlockedExchange(&g_planDone, 1);
    return 0;
}
static void RegenFinish();
bool RegenPoll() {          // true in the frame the new plan arrived
    if (!g_planBusy || !InterlockedCompareExchange(&g_planDone, 0, 0)) return false;
    g_planBusy = false;
    g_plan = std::move(g_planNext); g_planNext = PlanResult();
    Log("plan: computed in %.1f s", (GetTickCount() - g_planT0) / 1000.0f);
    RegenFinish();
    return true;
}
void Regenerate() {
    DIAG_SCOPE("plan.Regenerate");
    if (g_planBusy) return;
    g_dirty = false;
    if (g_areaChanged) { g_areaChanged = false; RebuildSlope(); g_rast.valid = false; }
    if (!g_area.ok) {
        g_quads.clear(); g_lines.clear(); g_outline.clear(); g_roadQuads.clear(); g_stopPts.clear(); g_crossPts.clear();
        g_pedPts.clear(); g_roadPts.clear(); g_driveLines.clear(); g_allPed.clear(); g_allRoad.clear();
        g_plan = PlanResult();
        return;
    }
    const Area& a = g_area;
    PlanInput in;
    in.poly = a.local; in.population = EffPopulation();
    in.gap = 10.0f - g_density * 0.095f;             // density 0 -> 10 m, 100 -> 0.5 m between building zones
    in.band = 8.0f - g_density * 0.035f;             // and 8 -> 4.5 m for the footpath strip between rows
    in.fillAll = g_fillAll;
    in.seed = g_houseSeed; in.houseMirror = g_houseMirror; in.houseTilt = (float)g_houseTilt;
    in.allEntrances = GetFileAttributesW((GameDir() + L"DistrictPlanner.oneentrance").c_str()) == INVALID_FILE_ATTRIBUTES;   // A/B: one footpath per building (v0.134)
    if (g_autoHouse) AutoHouses(a, in);      // nothing picked by the player: the mod picks what fits the area and the population
    else for (size_t i = 0; i < g_houseSel.size(); ++i) if (g_houseSel[i]) { in.houseTypes.push_back((int)i); in.houseWeights.push_back((float)g_houseShare[i]); }
    in.services = &g_services;
    {   int lay = g_layout;
        if (lay == 0) {     // auto: small houses -> village streets, blocks of flats -> microdistricts
            int n = 0, cap = 0;
            for (int t : in.houseTypes) { cap += catalog::All()[t].capacity; ++n; }
            lay = n && cap / n <= 20 ? 1 : 2;
        }
        in.perimeter = lay == 4;           // perimeter blocks: the microdistrict layout with houses only on the block edges
        if (in.perimeter && g_cornerSections)   // the L-shaped corner section for the block corners when the game has one (DLC3)
            for (size_t i = 0; i < catalog::All().size(); ++i) { const auto& t = catalog::All()[i];
                if (t.lshape && t.category == "LIVING" && t.capacity > 0) { in.cornerType = (int)i; break; } }
        in.layout = lay == 1 ? 2 : (lay == 2 || lay == 4) ? 1 : 0;
        in.stopsAllStreets = in.layout == 1;   // microdistricts: stops on the streets along the main one too (perimeter test: 198 houses far from the 2 main-street stops)
        in.blocks = lay != 3;
        in.ringRoad = g_ringRoad; in.ringCorners = g_ringCorners;
        in.courtyards = g_courtyards || GetFileAttributesW((GameDir() + L"DistrictPlanner.court").c_str()) != INVALID_FILE_ATTRIBUTES;
        in.boiler = g_boiler;
        in.autoStops = g_autoStops && in.layout == 2;
        if (in.autoStops) in.stopsU.clear();
        { FILE* f = _wfopen((GameDir() + L"DistrictPlanner.linkoff").c_str(), L"r"); if (f) { fscanf(f, "%f", &in.linkEndOff); fclose(f); } }
        in.straightLinks = GetFileAttributesW((GameDir() + L"DistrictPlanner.nostraight").c_str()) == INVALID_FILE_ATTRIBUTES;
        in.crossLinks = GetFileAttributesW((GameDir() + L"DistrictPlanner.nocross").c_str()) == INVALID_FILE_ATTRIBUTES;
        in.pairCrossings = GetFileAttributesW((GameDir() + L"DistrictPlanner.paircross").c_str()) != INVALID_FILE_ATTRIBUTES;
    }
    in.roadType = g_roadType; in.roadV = g_roadV; in.stopsU = g_stops; in.crossRoad = g_crossRoad;
    if (in.autoStops) in.stopsU.clear();   // was cleared above and then overwritten here: the default middle stop stood
                                           // beside the auto stop (user: "why two stops next to each other", 2026-11-29)
    for (size_t t = 0; t < catalog::All().size(); ++t) if (kStopIds[g_stopKind][0] && catalog::All()[t].id == kStopIds[g_stopKind]) in.stopType = (int)t; in.walkRadius = g_walk; in.maxDiff = g_maxDiff; in.streetSpacing = g_streetGap;
    for (int k = 0; k < 4; ++k) { in.utilRadius[k] = g_utilRadius[k]; in.utilBuild[k] = g_utilBuild[k]; if (k >= 2) in.utilPerPerson[k] = g_utilNorm[k]; }
    in.powerTrafo = g_powerTrafo; in.utilChain = g_utilChain;
    {   // node buildings the player already has: they serve houses in their radius, the plan adds none there
        static const char* nodeIds[4][3] = { { "water_substation", "", "" }, { "sewage_substation", "", "" },
                                             { "heating_endstation_small", "heating_endstation", "heating_endstation_big" }, { "eletric_substation", "", "" } };
        std::vector<eng::WorldBld> world; eng::ListBuildings(world);
        for (auto& w : world)
            for (int k = 0; k < 4; ++k) {
                if (!g_utilExisting[k]) continue;
                for (auto* id : nodeIds[k]) if (*id && w.id == id) { in.extNodes[k].push_back(WorldToLocal(a, w.pos)); break; }
            }
    }
    if (!g_rast.valid) {   // roads and footpaths already in the game, in the local frame (read with the raster)
        std::vector<std::vector<V3>> lines;
        eng::ListNetLines(0xf7a0, lines);
        for (auto& L : lines) { std::vector<V2> l; for (auto& p : L) l.push_back(WorldToLocal(a, p)); in.extRoads.push_back(l); }
        g_extPaths.clear();
        // footpaths and trails: besides 0xf968 the game keeps line networks at 0xf7a8, 0xf908 and 0xf8b0 that block
        // buildings the same way (refusal code 1, "building on a road"; found by v0.37.0 test, see docs/internals.md)
        for (int mo : { 0xf968, 0xf7a8, 0xf908, 0xf8b0 }) {
            eng::ListNetLines(mo, lines);
            for (auto& L : lines) { std::vector<V2> l; for (auto& p : L) l.push_back(WorldToLocal(a, p)); g_extPaths.push_back(l); }
        }
    }
    if (!g_rast.valid) { g_extRoadsL = in.extRoads; BuildRaster(a, in.extRoads); }
    in.extRoads = g_extRoadsL;
    in.occupied = [](float u, float v) { return g_rast.Occ(u, v); };     // existing buildings, roads (7 m), footpaths (4 m)
    in.height = [](float u, float v) { return g_rast.Height(u, v); };
    {   // connections of the buildings that already stand near the district, for feeding its networks
        std::vector<eng::WorldBld> world; eng::ListBuildings(world);
        std::map<std::string, int> byId;
        const auto& all = catalog::All();
        for (size_t t = 0; t < all.size(); ++t) byId[all[t].id] = (int)t;
        float cu = (a.minU + a.maxU) / 2, cv = (a.minV + a.maxV) / 2;
        for (auto& w : world) {
            auto it = byId.find(w.id); if (it == byId.end()) continue;
            const BuildingType& t = all[it->second];
            float c = cosf(w.yaw), sn = sinf(w.yaw);
            for (auto& cn : t.conns) {
                if (cn.kind != 3 && cn.kind != 4 && cn.kind != 6 && cn.kind != 7 && cn.kind != 9 && cn.kind != 11) continue;
                // model -> world: X along (cos yaw, -sin yaw), Z along (sin yaw, cos yaw) - the inverse of how the plan
                // turns a building for the build cursor (rotation = -plan angle)
                V3 p{ w.pos.x + cn.x * c + cn.z * sn, w.pos.y, w.pos.z - cn.x * sn + cn.z * c };
                V2 l = WorldToLocal(a, p);
                if (fabsf(l.u - cu) > 2500 || fabsf(l.v - cv) > 2500) continue;
                in.extPorts.push_back({ cn.kind, l.u, l.v, w.pos.y + cn.y - eng::TerrainHeight(p.x, p.z) });
            }
        }
        static size_t lastN = (size_t)-1;
        if (lastN != in.extPorts.size()) { lastN = in.extPorts.size(); Log("plan: %d standing buildings, %d of their ports can feed the district", (int)world.size(), (int)lastN); }
    }
    g_planSvc = g_services; in.services = &g_planSvc;
    g_planIn = in; g_planDone = 0; g_planBusy = true; g_planT0 = GetTickCount();
    HANDLE th = CreateThread(nullptr, 64u << 20, PlanWorker, nullptr, 0, nullptr);   // 64 MB stack: the planner recurses
    if (th) CloseHandle(th); else { PlanWorkerBody(); InterlockedExchange(&g_planDone, 1); }
}
static void RegenFinish() {
    const Area& a = g_area; const PlanInput& in = g_planIn;
    g_quads.clear(); g_lines.clear(); g_outline.clear(); g_roadQuads.clear(); g_stopPts.clear(); g_crossPts.clear();
    g_pedPts.clear(); g_roadPts.clear(); g_driveLines.clear(); g_allPed.clear(); g_allRoad.clear();
    Log("plan: %d game roads, %d game footpaths seen; %d street ends joined, %d plan pieces dropped, %.0f m of street left out on steep ground; layout %d, straight links %d, missed %d, link end +%.1f m", (int)in.extRoads.size(), (int)g_extPaths.size(), g_plan.joinedRoads, g_plan.droppedRoads, g_plan.steepCut, in.layout, g_plan.straightLinks, g_plan.straightMiss, in.linkEndOff);
    {   // air pollution over the district: the worst cell of the game's 200 m grid under the outline
        g_polA = g_polB = 0; g_polOk = false;
        static bool gridLogged = false; if (!gridLogged) { gridLogged = true; eng::LogPollutionGrid(); }
        for (float u = a.minU; u <= a.maxU; u += 50)
            for (float v = a.minV; v <= a.maxV; v += 50) {
                if (!PolyContains(a.local, u, v)) continue;
                V3 w = LocalToWorld(a, u, v, 0); float pa, pb;
                if (eng::PollutionAt(w.x, w.z, pa, pb)) { g_polOk = true; g_polA = std::max(g_polA, pa); g_polB = std::max(g_polB, pb); }
            }
        static float lastA = -1, lastB = -1;
        if (g_polOk && (g_polA != lastA || g_polB != lastB)) { lastA = g_polA; lastB = g_polB; Log("pollution over the district: max %.4f / %.4f (cell floats 0 / 1)", g_polA, g_polB); }
    }
    if (g_rebuilds) snprintf(g_rebuildNote, sizeof(g_rebuildNote), T("План пересобран (%d): %d зданий, %d отброшено как оторванные."), g_rebuilds, (int)g_plan.buildings.size(), g_plan.cutOff);
    if (g_plan.cutOff) Log("plan: %d buildings and %d footpaths dropped - not joined to the street net", g_plan.cutOff, g_plan.cutOffPaths);
    {
        std::vector<eng::WorldBld> world; eng::ListBuildings(world);
        const auto& all = catalog::All();
        if (GetFileAttributesW((GameDir() + L"DistrictPlanner.portcheck").c_str()) != INVALID_FILE_ATTRIBUTES) {
            DeleteFileW((GameDir() + L"DistrictPlanner.portcheck").c_str());
            // debug: compare where our own placed nodes' ports should be (plan) with the formula on the standing building
            for (auto& b : g_plan.buildings) {
                if (b.net < 0) continue;
                const BuildingType& t = all[b.type];
                V3 o = LocalToWorld(a, b.ou, b.ov, 0);
                { float bd = 1e9f; const eng::WorldBld* bw = nullptr;
                  for (auto& w : world) if (w.id == t.id) { float d = fabsf(w.pos.x - o.x) + fabsf(w.pos.z - o.z); if (d < bd) { bd = d; bw = &w; } }
                  Log("PORTNEAR %s plan origin %.1f %.1f nearest same-id %.1f m at %.1f %.1f yaw %.3f", t.id.c_str(), o.x, o.z, bd, bw ? bw->pos.x : 0, bw ? bw->pos.z : 0, bw ? bw->yaw : 0); }
                for (auto& w : world) {
                    if (w.id != t.id || fabsf(w.pos.x - o.x) + fabsf(w.pos.z - o.z) > 40) continue;
                    float c = cosf(w.yaw), sn = sinf(w.yaw);
                    for (auto& cn : t.conns) {
                        if (cn.kind < 2) continue;
                        V2 pl = PlacedTurn(b, cn.x, cn.z);
                        V3 want = LocalToWorld(a, b.ou + pl.u, b.ov + pl.v, 0);
                        V3 f1{ w.pos.x + cn.x * c + cn.z * sn, 0, w.pos.z - cn.x * sn + cn.z * c };
                        V3 f2{ w.pos.x + cn.x * c - cn.z * sn, 0, w.pos.z + cn.x * sn + cn.z * c };
                        Log("PORT %s kind %d yaw %.3f plan rot %d: want %.1f %.1f | f1 %.1f %.1f | f2 %.1f %.1f | origin plan %.1f %.1f world %.1f %.1f",
                            t.id.c_str(), cn.kind, w.yaw, b.rot, want.x, want.z, f1.x, f1.z, f2.x, f2.z, o.x, o.z, w.pos.x, w.pos.z);
                    }
                }
            }
        }
    }


    const auto& all = catalog::All();
    for (auto& b : g_plan.buildings) {
        Quad q; q.type = b.type; q.pad = b.pad; q.h = std::max(3.0f, all[b.type].height); q.tooFar = b.tooFar;
        // the model's own box (as the game shows it), not the lot: a transformer's lot is 28 m wider for its poles and
        // looked like a long strip (user, 2026-11-29: "areas differ from the game")
        const BuildingType& bt = all[b.type];
        const float cx[4] = { bt.cx - bt.sx / 2, bt.cx + bt.sx / 2, bt.cx + bt.sx / 2, bt.cx - bt.sx / 2 };
        const float cz[4] = { bt.cz - bt.sz / 2, bt.cz - bt.sz / 2, bt.cz + bt.sz / 2, bt.cz + bt.sz / 2 };
        for (int k = 0; k < 4; ++k) { V2 o = PlacedTurn(b, cx[k], cz[k]); q.g[k] = LocalToWorld(a, b.ou + o.u, b.ov + o.v); }
        // every connection point of the model, like the game's markers: road (orange), pedestrian (green)
        for (auto& cn : bt.conns) if (cn.kind == 0 || cn.kind == 1) {
            V2 o = PlacedTurn(b, cn.x, cn.z);
            (cn.kind == 0 ? g_allPed : g_allRoad).push_back(LocalToWorld(a, b.ou + o.u, b.ov + o.v, 0.5f));
        }
        q.mid = LocalToWorld(a, b.u, b.v);
        g_quads.push_back(q);
    }
    for (auto& p : g_plan.paths) g_lines.push_back(Sample(a, p.u1, p.v1, p.u2, p.v2));
    for (auto& rd : g_plan.roads) {
        float len = fabsf(rd.u2 - rd.u1); int n = std::max(1, (int)(len / 8.0f));
        for (int i = 0; i < n; ++i) {
            float u0 = rd.u1 + (rd.u2 - rd.u1) * i / n, u1 = rd.u1 + (rd.u2 - rd.u1) * (i + 1) / n;
            Cell c; c.col = IM_COL32(70, 70, 78, 200);
            c.c[0] = LocalToWorld(a, u0, rd.v1 - rd.width / 2); c.c[1] = LocalToWorld(a, u1, rd.v1 - rd.width / 2);
            c.c[2] = LocalToWorld(a, u1, rd.v1 + rd.width / 2); c.c[3] = LocalToWorld(a, u0, rd.v1 + rd.width / 2);
            g_roadQuads.push_back(c);
        }
        g_lines.push_back(Sample(a, rd.u1, rd.v1, rd.u2, rd.v2));       // centre line
    }
    for (int k = 0; k < 4; ++k) {
        g_utilLines[k].clear(); g_utilPts[k].clear();
        for (auto& s : g_plan.utilLines) if (s.net == k) g_utilLines[k].push_back(Sample(a, s.u1, s.v1, s.u2, s.v2));
        for (auto& nd : g_plan.utilNodes[k]) g_utilPts[k].push_back(LocalToWorld(a, nd.u, nd.v, 1.0f));
    }
    for (auto& p : g_plan.drives) g_driveLines.push_back(Sample(a, p.u1, p.v1, p.u2, p.v2, 5.0f));
    auto strip = [&](float u1, float v1, float u2, float v2, float width, ImU32 col) {     // a band of the real width
        float len = hypotf(u2 - u1, v2 - v1); if (len < 0.1f) return;
        float nu = -(v2 - v1) / len * width / 2, nv = (u2 - u1) / len * width / 2;
        int n = std::max(1, (int)(len / 8.0f));
        for (int i = 0; i < n; ++i) {
            float t0 = (float)i / n, t1 = (float)(i + 1) / n;
            float a0 = u1 + (u2 - u1) * t0, b0 = v1 + (v2 - v1) * t0, a1 = u1 + (u2 - u1) * t1, b1 = v1 + (v2 - v1) * t1;
            Cell c; c.col = col;
            c.c[0] = LocalToWorld(a, a0 + nu, b0 + nv); c.c[1] = LocalToWorld(a, a1 + nu, b1 + nv);
            c.c[2] = LocalToWorld(a, a1 - nu, b1 - nv); c.c[3] = LocalToWorld(a, a0 - nu, b0 - nv);
            g_roadQuads.push_back(c);
        }
    };
    for (auto& p : g_plan.drives) strip(p.u1, p.v1, p.u2, p.v2, 8.0f, IM_COL32(70, 70, 78, 200));
    for (size_t k = 0; k < g_plan.paths.size(); ++k) {
        const auto& p = g_plan.paths[k];
        if (k < g_plan.pathBuild.size() && !g_plan.pathBuild[k]) continue;      // the street's edge: nothing built
        strip(p.u1, p.v1, p.u2, p.v2, 2.5f, IM_COL32(205, 205, 200, 150));
    }
    for (auto& s : g_plan.pedPts) g_pedPts.push_back(LocalToWorld(a, s.u, s.v, 0.5f));
    for (auto& s : g_plan.roadPts) g_roadPts.push_back(LocalToWorld(a, s.u, s.v, 0.5f));
    for (auto& s : g_plan.stops) g_stopPts.push_back(LocalToWorld(a, s.u, s.v, 1.0f));
    for (auto& s : g_plan.crossings) g_crossPts.push_back(LocalToWorld(a, s.u, s.v, 0.6f));
    size_t n = a.local.size();
    for (size_t i = 0; i < n; ++i) g_outline.push_back(Sample(a, a.local[i].u, a.local[i].v, a.local[(i + 1) % n].u, a.local[(i + 1) % n].v));
}

// ---------- world drawing ----------
ImU32 CategoryColor(const std::string& c, int alpha) {
    if (c == "LIVING")     return IM_COL32(90, 160, 255, alpha);
    if (c == "SHOP")       return IM_COL32(255, 170, 40, alpha);
    if (c == "PUB")        return IM_COL32(200, 120, 60, alpha);
    if (c == "KINDERGARTEN" || c == "SCHOOL") return IM_COL32(120, 220, 120, alpha);
    if (c == "KINO" || c == "SPORT")          return IM_COL32(200, 110, 230, alpha);
    if (c == "MONUMENT" || c == "ATTRACTION") return IM_COL32(60, 200, 190, alpha);
    if (c == "HOSPITAL")   return IM_COL32(240, 80, 80, alpha);
    return IM_COL32(200, 200, 200, alpha);
}
// One palette for the zone map and the plan preview (user, 2026-11-30): what a building is for. Industry by its main
// product, all warehouses one colour, utility nodes in the colour of their network, transport light grey.
ImU32 BuildingColor(const BuildingType& t, int alpha) {
    const std::string& c = t.category;
    auto has = [](const std::string& s, const char* w) { return s.find(w) != std::string::npos; };
    if (c == "LIVING" || c == "HOTEL") return IM_COL32(90, 160, 255, alpha);
    if (c == "SHOP" || c == "PUB" || c == "CAR_DEALER") return IM_COL32(255, 170, 40, alpha);
    if (c == "KINDERGARTEN" || c == "SCHOOL" || c == "UNIVERSITY" || c == "ORPHANAGE") return IM_COL32(120, 220, 120, alpha);
    if (c == "HOSPITAL") return IM_COL32(240, 80, 80, alpha);
    if (c == "KINO" || c == "CHURCH" || c == "MONUMENT" || c == "ATTRACTION" || c == "BROADCAST") return IM_COL32(200, 110, 230, alpha);
    if (c == "SPORT") return IM_COL32(60, 200, 190, alpha);
    if (c == "STORAGE" || has(c, "CARGO_STATION") || c == "CONTAINER_FACILITY") return IM_COL32(150, 120, 90, alpha);
    if (c == "POWERPLANT" || c == "ELETRIC_IMPORT" || c == "ELETRIC_EXPORT") return IM_COL32(250, 220, 40, alpha);
    if (c == "SUBSTATION" || c == "TRANSFORMATOR" || c == "RAIL_TRAFO") return IM_COL32(230, 210, 70, alpha);
    if (has(c, "HEATING")) return IM_COL32(230, 60, 50, alpha);
    if (has(c, "WATER")) return IM_COL32(40, 110, 230, alpha);
    if (has(c, "SEWAGE")) return IM_COL32(130, 85, 45, alpha);
    if (has(c, "TRASH") || has(c, "GARBAGE") || c == "SCRAPYARD") return IM_COL32(110, 120, 90, alpha);
    if (has(c, "PASSANGER") || has(c, "WAITING") || has(c, "PARKING") || has(c, "DEPO") || has(c, "AIRPLANE") || has(c, "GATE")
        || c == "GAS_STATION" || c == "SHIP_DOCK" || has(c, "OFFICE") || c == "ENGINE" || c == "PEDESTRIAN_BRIDGE") return IM_COL32(205, 205, 210, alpha);
    // industry, mines, farms: by the first product
    std::string p = t.prod.empty() ? t.id : t.prod[0].first;
    if (has(p, "oil") || has(p, "fuel") || has(p, "bitumen")) return IM_COL32(35, 35, 35, alpha);
    if (has(p, "coal")) return IM_COL32(85, 85, 90, alpha);
    if (has(p, "iron") || has(p, "steel") || has(p, "alumin") || has(p, "bauxite") || has(p, "uran")) return IM_COL32(120, 140, 165, alpha);
    if (has(p, "wood") || has(p, "boards")) return IM_COL32(140, 90, 40, alpha);
    if (has(p, "food") || has(p, "meat") || has(p, "plants") || has(p, "livestock") || has(p, "alcohol") || c == "FARM" || c == "FIELD") return IM_COL32(70, 170, 60, alpha);
    if (has(p, "chemic") || has(p, "plastic")) return IM_COL32(150, 70, 190, alpha);
    if (has(p, "gravel") || has(p, "cement") || has(p, "concrete") || has(p, "bricks") || has(p, "prefab") || has(p, "asphalt")) return IM_COL32(215, 190, 130, alpha);
    if (has(p, "eletronic") || has(p, "component")) return IM_COL32(40, 190, 190, alpha);
    if (has(p, "fabric") || has(p, "clothes")) return IM_COL32(240, 130, 180, alpha);
    return IM_COL32(200, 200, 200, alpha);
}
bool Proj(const V3& w, ImVec2& s) {
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    return eng::WorldToScreen(w, ds.x, ds.y, s.x, s.y);
}
void DrawPolyline(ImDrawList* dl, const std::vector<V3>& pts, ImU32 col, float thick) {
    bool have = false; ImVec2 prev, s;
    for (auto& p : pts) {
        if (!Proj(p, s)) { have = false; continue; }
        if (have) dl->AddLine(prev, s, col, thick);
        prev = s; have = true;
    }
}
// A line as a solid band of its real width on the ground (user, 2026-11-30: "the road goes in circles - make it one
// solid line with a sharp cut at the ends, and count the road with its kerbs"): the two edges are offset along the
// mitred normal at every point, so neighbouring quads share their edges (no overlaps, no discs), the ends are cut
// square. Roads are drawn with their kerbs and pavements (g_drawRoadW, default 12 m - the game keeps no road kind in
// a piece, see docs/internals.md).
float g_drawRoadW = 12.0f;
// drawn width of a road by its kind (piece+0x120 / the line type of a road tool): g_drawRoadW is an asphalt road with
// kerbs; gravel / mud narrower, with pavements or tram wider, one lane narrow (user, 2026-11-30: "as wide as the road")
float RoadDrawW(int type) {
    // (user 2026-12-11, screenshots: the zone is wider than the road itself, the game's own yellow piece edge lies inside it - 0.73 of 12.1 m = 8.8 m; the kerbs and the bare ground beside
    // them were inside it: 0.85 of the former width)
    const float w = g_drawRoadW * 0.73f;
    switch (type) { case -1: case 0: return w * 0.75f; case 2: case 4: return w * 1.33f; case 8: return w * 0.6f; default: return w; }
}
void DrawBand(ImDrawList* dl, const std::vector<V3>& l, float w, ImU32 col, int* budget = nullptr) {
    const size_t n = l.size(); if (n < 2 || w <= 0) return;
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    auto onScr = [&](const ImVec2& a) { return a.x == a.x && a.y == a.y && a.x > -ds.x && a.x < 2 * ds.x && a.y > -ds.y && a.y < 2 * ds.y; };
    std::vector<ImVec2> L(n), R(n); std::vector<char> ok(n, 0);
    for (size_t i = 0; i < n; ++i) {
        float ax = 0, az = 0;      // direction in, out
        float d1x = 0, d1z = 0, d2x = 0, d2z = 0;
        if (i > 0) { float dx = l[i].x - l[i - 1].x, dz = l[i].z - l[i - 1].z, dl2 = hypotf(dx, dz); if (dl2 > 1e-3f) { d1x = dx / dl2; d1z = dz / dl2; } }
        if (i + 1 < n) { float dx = l[i + 1].x - l[i].x, dz = l[i + 1].z - l[i].z, dl2 = hypotf(dx, dz); if (dl2 > 1e-3f) { d2x = dx / dl2; d2z = dz / dl2; } }
        if (i == 0) { d1x = d2x; d1z = d2z; } if (i + 1 == n) { d2x = d1x; d2z = d1z; }
        ax = d1x + d2x; az = d1z + d2z; float al = hypotf(ax, az);
        if (al < 1e-3f) { ax = d2x; az = d2z; al = 1; }
        ax /= al; az /= al;
        float nx = -az, nz = ax;                                   // mitred normal
        float cosh = nx * -d2z + nz * d2x; float m = w / 2 / std::max(0.5f, fabsf(cosh));   // longer at a bend, at most 2x
        V3 a{ l[i].x + nx * m, l[i].y, l[i].z + nz * m }, b{ l[i].x - nx * m, l[i].y, l[i].z - nz * m };
        ok[i] = Proj(a, L[i]) && Proj(b, R[i]) && onScr(L[i]) && onScr(R[i]);
    }
    for (size_t i = 0; i + 1 < n; ++i) {
        if (!ok[i] || !ok[i + 1]) continue;
        if (budget && (*budget)-- <= 0) return;
        dl->AddQuadFilled(L[i], L[i + 1], R[i + 1], R[i], col);
    }
}
void DrawCells(ImDrawList* dl, const std::vector<Cell>& cells) {
    for (auto& c : cells) {
        ImVec2 s[4]; bool ok = true;
        for (int i = 0; i < 4 && ok; ++i) ok = Proj(c.c[i], s[i]);
        if (ok) dl->AddQuadFilled(s[0], s[1], s[2], s[3], c.col);
    }
}

void DrawBuilding(ImDrawList* dl, const Quad& q) {
    const BuildingType& b = catalog::All()[q.type];
    ImVec2 g[4]; bool ok = true;
    for (int i = 0; i < 4 && ok; ++i) ok = Proj(q.g[i], g[i]);
    if (!ok) return;
    ImU32 line = q.tooFar ? IM_COL32(255, 60, 50, 255) : BuildingColor(b, 255);
    float lineW = q.tooFar ? 2.5f : 1.5f;
    ImVec2 labelAt; bool haveLabel = Proj(q.mid, labelAt);
    float minX = std::min(std::min(g[0].x, g[1].x), std::min(g[2].x, g[3].x));
    float maxX = std::max(std::max(g[0].x, g[1].x), std::max(g[2].x, g[3].x));

    if (g_showLevel) {      // translucent box standing on the levelled pad, yellow = what happens to the ground
        ImVec2 lo[4], hi[4];
        for (int i = 0; i < 4 && ok; ++i) {
            ok = Proj(V3{ q.g[i].x, q.pad, q.g[i].z }, lo[i]) && Proj(V3{ q.g[i].x, q.pad + q.h, q.g[i].z }, hi[i]);
        }
        if (!ok) return;
        for (int i = 0; i < 4; ++i) {
            int j = (i + 1) % 4;
            dl->AddQuadFilled(lo[i], lo[j], hi[j], hi[i], BuildingColor(b, 60));
            dl->AddLine(lo[i], hi[i], line, 1.0f);
        }
        dl->AddQuadFilled(hi[0], hi[1], hi[2], hi[3], BuildingColor(b, 85));
        dl->AddQuad(hi[0], hi[1], hi[2], hi[3], line, lineW);
        const ImU32 yellow = IM_COL32(255, 225, 40, 255);
        dl->AddQuad(lo[0], lo[1], lo[2], lo[3], yellow, 2.0f);                 // the levelled pad
        for (int i = 0; i < 4; ++i) dl->AddLine(lo[i], g[i], yellow, 2.0f);    // cut (ground above) or fill (ground below)
        haveLabel = haveLabel && Proj(V3{ q.mid.x, q.pad + q.h, q.mid.z }, labelAt);
    } else {
        dl->AddQuadFilled(g[0], g[1], g[2], g[3], BuildingColor(b, 90));
        dl->AddQuad(g[0], g[1], g[2], g[3], line, lineW);
    }
    ImVec2 ts = ImGui::CalcTextSize(b.name.c_str());
    if (haveLabel && ts.x < (maxX - minX)) {
        dl->AddText(ImVec2(labelAt.x - ts.x / 2 + 1, labelAt.y - ts.y / 2 + 1), IM_COL32(0, 0, 0, 220), b.name.c_str());
        dl->AddText(ImVec2(labelAt.x - ts.x / 2, labelAt.y - ts.y / 2), IM_COL32(255, 255, 255, 255), b.name.c_str());
    }
}

void DrawWorld() {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (g_showSlope) DrawCells(dl, g_slope);
    for (auto& l : g_outline) DrawPolyline(dl, l, IM_COL32(255, 235, 80, 230), 2.5f);
    // the same style as the zone map: streets and driveways orange bands with their kerbs, footpaths green bands
    for (auto& rd : g_plan.roads) DrawBand(dl, Sample(g_area, rd.u1, rd.v1, rd.u2, rd.v2), RoadDrawW(1), IM_COL32(255, 140, 30, 175));
    for (auto& l : g_driveLines) DrawBand(dl, l, RoadDrawW(1), IM_COL32(255, 140, 30, 175));
    for (size_t k = 0; k < g_plan.paths.size(); ++k) {
        const auto& p = g_plan.paths[k];
        if (k < g_plan.pathBuild.size() && !g_plan.pathBuild[k]) continue;      // the street's own pavement
        DrawBand(dl, Sample(g_area, p.u1, p.v1, p.u2, p.v2), 2.5f, IM_COL32(110, 235, 110, 200));
    }
    for (int k = 0; k < 4; ++k) {
        if (!g_utilShow[k]) continue;
        for (auto& l : g_utilLines[k]) DrawBand(dl, l, 1.2f, kUtilCol[k]);
        for (auto& p : g_utilPts[k]) {
            ImVec2 sp;
            if (!Proj(p, sp)) continue;
            dl->AddRectFilled(ImVec2(sp.x - 7, sp.y - 7), ImVec2(sp.x + 7, sp.y + 7), kUtilCol[k], 2.0f);
            dl->AddRect(ImVec2(sp.x - 7, sp.y - 7), ImVec2(sp.x + 7, sp.y + 7), IM_COL32(30, 30, 30, 255), 2.0f, 0, 1.5f);
        }
    }
    for (auto& q : g_quads) DrawBuilding(dl, q);
    ImVec2 s;
    for (auto& c : g_allPed) if (Proj(c, s)) dl->AddCircle(s, 3.5f, IM_COL32(60, 200, 90, 255), 0, 1.5f);          // every pedestrian point (free ones hollow)
    for (auto& c : g_allRoad) if (Proj(c, s)) dl->AddRect(ImVec2(s.x - 3.5f, s.y - 3.5f), ImVec2(s.x + 3.5f, s.y + 3.5f), IM_COL32(255, 150, 40, 255), 0, 0, 1.5f);   // every road point
    for (auto& c : g_pedPts) if (Proj(c, s)) {          // footpath entrance of a building
        dl->AddCircleFilled(s, 4.5f, IM_COL32(60, 200, 90, 255)); dl->AddCircle(s, 4.5f, IM_COL32(20, 20, 20, 255), 0, 1.2f);
    }
    for (auto& c : g_gapPts) if (Proj(c, s)) { dl->AddCircle(s, 11.0f, IM_COL32(220, 30, 30, 255), 0, 3.0f); }   // gap found after the build
    for (auto& c : g_roadPts) if (Proj(c, s)) {         // road connection of a building
        dl->AddRectFilled(ImVec2(s.x - 5, s.y - 5), ImVec2(s.x + 5, s.y + 5), IM_COL32(255, 150, 40, 255));
        dl->AddRect(ImVec2(s.x - 5, s.y - 5), ImVec2(s.x + 5, s.y + 5), IM_COL32(20, 20, 20, 255), 0, 0, 1.2f);
    }
    for (auto& c : g_crossPts) if (Proj(c, s)) {       // pedestrian crossing
        for (int k = -2; k <= 2; ++k) dl->AddLine(ImVec2(s.x + k * 4.0f, s.y - 6), ImVec2(s.x + k * 4.0f, s.y + 6), IM_COL32(255, 255, 255, 255), 2.0f);
    }
    for (size_t i = 0; i < g_stopPts.size(); ++i) if (Proj(g_stopPts[i], s)) {
        bool hot = (int)i == g_hoverStop || (int)i == g_dragStop;
        dl->AddCircleFilled(s, hot ? 13.0f : 10.0f, IM_COL32(40, 110, 220, 255));
        dl->AddCircle(s, hot ? 13.0f : 10.0f, IM_COL32(255, 255, 255, 255), 0, 2.0f);
        const char* t = T("Остановка");
        ImVec2 ts = ImGui::CalcTextSize(t);
        dl->AddRectFilled(ImVec2(s.x - ts.x / 2 - 4, s.y - 34), ImVec2(s.x + ts.x / 2 + 4, s.y - 14), IM_COL32(0, 0, 0, 170), 4);
        dl->AddText(ImVec2(s.x - ts.x / 2, s.y - 33), IM_COL32(255, 255, 255, 255), t);
    }
}

// Drag a stop on the map: the street follows it and the district is rebuilt around the new place.
void StopsInteraction() {
    ImGuiIO& io = ImGui::GetIO();
    if (g_dragStop >= 0) {
        if (!ImGui::IsMouseDown(0) || g_dragStop >= (int)g_stops.size()) { g_dragStop = -1; return; }
        V3 hit;
        if (eng::ScreenToTerrain(io.MousePos.x, io.MousePos.y, io.DisplaySize.x, io.DisplaySize.y, hit)) {
            V2 l = WorldToLocal(g_area, hit);
            g_stops[g_dragStop] = l.u;
            g_roadV = std::clamp(l.v, g_area.minV + 12, g_area.maxV - 12);
            g_dirty = true;
        }
        return;
    }
    g_hoverStop = -1;
    if (io.WantCaptureMouse) return;
    ImVec2 s;
    for (size_t i = 0; i < g_stopPts.size(); ++i)
        if (Proj(g_stopPts[i], s) && fabsf(s.x - io.MousePos.x) < 16 && fabsf(s.y - io.MousePos.y) < 16) g_hoverStop = (int)i;
    if (g_hoverStop >= 0) {
        ImGui::SetTooltip(T("Перетащите остановку — район перестроится"));
        if (ImGui::IsMouseClicked(0)) { g_dragStop = g_hoverStop; if (g_dragStop >= 0) g_autoStops = false; }
    }
}

// Outline drawing: every click adds a corner; click the first corner (or press Enter) to close.
// Brush outline: the painted cells (5 m) -> the outer boundary of the biggest painted patch as a polygon, simplified.
std::vector<V3> BrushOutline() {
    std::vector<V3> out;
    if (g_brushCells.empty()) return out;
    int i0 = 1 << 30, j0 = 1 << 30, i1 = -(1 << 30), j1 = -(1 << 30);
    for (auto& c : g_brushCells) { i0 = std::min(i0, c.first); i1 = std::max(i1, c.first); j0 = std::min(j0, c.second); j1 = std::max(j1, c.second); }
    int W = i1 - i0 + 3, H = j1 - j0 + 3;
    std::vector<char> g((size_t)W * H, 0);
    for (auto& c : g_brushCells) g[(size_t)(c.second - j0 + 1) * W + (c.first - i0 + 1)] = 1;
    auto at = [&](int x, int y) { return x >= 0 && y >= 0 && x < W && y < H && g[(size_t)y * W + x]; };
    // boundary walk on cell corners, starting at the top-left corner of the first filled cell (left-hand rule)
    int sx = -1, sy = -1;
    for (int y = 0; y < H && sx < 0; ++y) for (int x = 0; x < W; ++x) if (at(x, y)) { sx = x; sy = y; break; }
    if (sx < 0) return out;
    std::vector<std::pair<int, int>> pts;
    int x = sx, y = sy, dir = 0;            // corner coordinates; dir 0 +x, 1 +y, 2 -x, 3 -y
    const int dx[4] = { 1, 0, -1, 0 }, dy[4] = { 0, 1, 0, -1 };
    for (int step = 0; step < 200000; ++step) {
        pts.push_back({ x, y });
        // cells left / right of the edge ahead (the filled side kept on the right)
        for (int t = 0; t < 4; ++t) {
            int nd = (dir + 3 + t) % 4;      // try left turn first, then straight, right, back
            int ex = x + dx[nd], ey = y + dy[nd];
            // the edge from (x,y) to (ex,ey) has the cell on its right filled and the cell on its left empty
            int rx = nd == 0 ? x : nd == 1 ? x - 1 : nd == 2 ? x - 1 : x, ry = nd == 0 ? y : nd == 1 ? y : nd == 2 ? y - 1 : y - 1;
            int lx = nd == 0 ? x : nd == 1 ? x : nd == 2 ? x - 1 : x - 1, ly = nd == 0 ? y - 1 : nd == 1 ? y : nd == 2 ? y : y - 1;
            if (at(rx, ry) && !at(lx, ly)) { dir = nd; x = ex; y = ey; break; }
        }
        if (x == sx && y == sy) break;
    }
    // corners -> world, then drop points that keep the line within 6 m (Douglas-Peucker light: collinear removal)
    std::vector<V2> poly;
    for (auto& p : pts) poly.push_back({ (p.first + i0 - 1) * 5.0f, (p.second + j0 - 1) * 5.0f });
    // keep a corner when any boundary point since the last kept corner strays > 4 m from the straight line to it
    // (v0.49 compared only the last point, always < 6 m away: every outline collapsed to 2 points)
    std::vector<V2> simp;
    size_t anchor = 0;
    if (!poly.empty()) simp.push_back(poly[0]);
    for (size_t k = 2; k < poly.size(); ++k) {
        const V2& a = poly[anchor]; const V2& c = poly[k];
        float L = std::max(0.01f, hypotf(c.u - a.u, c.v - a.v));
        bool bad = false;
        for (size_t m = anchor + 1; m < k && !bad; ++m)
            if (fabsf((poly[m].u - a.u) * (c.v - a.v) - (poly[m].v - a.v) * (c.u - a.u)) / L > 4.0f) bad = true;
        if (bad) { anchor = k - 1; simp.push_back(poly[anchor]); }
    }
    if (simp.size() > 64) { std::vector<V2> t; for (size_t k = 0; k < simp.size(); k += (simp.size() + 63) / 64) t.push_back(simp[k]); simp = t; }
    for (auto& p : simp) out.push_back({ p.u, eng::TerrainHeight(p.u, p.v), p.v });
    return out;
}

// The view centre = the ground under the middle of the screen, from this frame's matrices (the game's own look-at
// copies are not refreshed while the player drags the view: moves made from them landed anywhere).
static int g_camCheck = 0; static float g_camGX = 0, g_camGZ = 0;
bool ViewCentre(V3& out) {
    ImGuiIO& io = ImGui::GetIO();
    return eng::ScreenToTerrain(io.DisplaySize.x / 2, io.DisplaySize.y / 2, io.DisplaySize.x, io.DisplaySize.y, out);
}
void ViewGoTo(float x, float z) {
    V3 c; if (!ViewCentre(c)) { Log("camera: no ground under the screen centre"); return; }
    eng::MoveCamera(x - c.x, 0, z - c.z);
    g_camCheck = 30; g_camGX = x; g_camGZ = z;
    Log("camera: centre %.0f %.0f -> goal %.0f %.0f", c.x, c.z, x, z);
}
void ViewCheckTick() {
    if (g_camCheck <= 0 || --g_camCheck) return;
    V3 c; if (ViewCentre(c)) Log("camera: centre now %.0f %.0f, goal %.0f %.0f, off %.1f m", c.x, c.z, g_camGX, g_camGZ, hypotf(c.x - g_camGX, c.z - g_camGZ));
}

void FinishBrush() {
    auto pts = BrushOutline();
    Log("brush: %d cells -> outline %d points", (int)g_brushCells.size(), (int)pts.size());
    if (pts.size() >= 3) SetArea(pts);
    g_brushCells.clear(); g_pick = false;
}

void Picking() {
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImU32 yellow = IM_COL32(255, 235, 80, 255);
    if (g_drawTool == 0 || g_drawTool == 2) {
        V3 hit;
        bool ok = !io.WantCaptureMouse && eng::ScreenToTerrain(io.MousePos.x, io.MousePos.y, io.DisplaySize.x, io.DisplaySize.y, hit);
        static bool rmbWasR = false; const bool rmbNowR = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0; const bool rmbR = ImGui::IsMouseClicked(1) || (rmbNowR && !rmbWasR); rmbWasR = rmbNowR;
        if (rmbR) { g_pick = false; g_pickShape = 0; g_draft.clear(); g_brushCells.clear(); return; }
        if (g_pickShape == 4 && ok && ImGui::IsMouseClicked(0)) {   // a figure stamp: one click puts its centre
            std::vector<V3> one{ { hit.x, eng::TerrainHeight(hit.x, hit.z), hit.z } }; g_pickShape = 0; SetArea(one); g_pick = false; return; }
        char buf[200];
        if (g_drawTool == 0) {          // rectangle: first corner, opposite corner
            if (ok && !g_draft.empty()) {
                const V3& a = g_draft[0];
                V3 c[4] = { { a.x, 0, a.z }, { hit.x, 0, a.z }, { hit.x, 0, hit.z }, { a.x, 0, hit.z } };
                std::vector<V3> line;
                for (int e = 0; e < 4; ++e) for (int k = 0; k <= 10; ++k) {
                    const V3& p = c[e]; const V3& q = c[(e + 1) % 4];
                    V3 w{ p.x + (q.x - p.x) * k / 10, 0, p.z + (q.z - p.z) * k / 10 }; w.y = eng::TerrainHeight(w.x, w.z) + 0.3f; line.push_back(w);
                }
                if (g_pickShape == 1 || g_pickShape == 2) {   // a square from the first corner / a circle round the first point
                    line.clear(); const float r = g_pickShape == 2 ? hypotf(hit.x - a.x, hit.z - a.z) : std::min(fabsf(hit.x - a.x), fabsf(hit.z - a.z));
                    const float sx = hit.x >= a.x ? 1.0f : -1.0f, sz = hit.z >= a.z ? 1.0f : -1.0f;
                    if (g_pickShape == 2) for (int k = 0; k <= 48; ++k) { float t = k * 6.2832f / 48; V3 w{ a.x + cosf(t) * r, 0, a.z + sinf(t) * r }; w.y = eng::TerrainHeight(w.x, w.z) + 0.3f; line.push_back(w); }
                    else { V3 q[5] = { { a.x, 0, a.z }, { a.x + sx * r, 0, a.z }, { a.x + sx * r, 0, a.z + sz * r }, { a.x, 0, a.z + sz * r }, { a.x, 0, a.z } };
                        for (int e = 0; e < 4; ++e) for (int k = 0; k <= 10; ++k) { V3 w{ q[e].x + (q[e + 1].x - q[e].x) * k / 10, 0, q[e].z + (q[e + 1].z - q[e].z) * k / 10 }; w.y = eng::TerrainHeight(w.x, w.z) + 0.3f; line.push_back(w); } }
                    DrawPolyline(dl, line, yellow, 2.5f);
                    if (ImGui::IsMouseClicked(0) && r > 4) {
                        std::vector<V3> pts;
                        if (g_pickShape == 2) for (int k = 0; k < 48; ++k) { float t = k * 6.2832f / 48; pts.push_back({ a.x + cosf(t) * r, 0, a.z + sinf(t) * r }); }
                        else { pts = { { a.x, 0, a.z }, { a.x + sx * r, 0, a.z }, { a.x + sx * r, 0, a.z + sz * r }, { a.x, 0, a.z + sz * r } }; }
                        for (auto& p : pts) p.y = eng::TerrainHeight(p.x, p.z);
                        g_pickShape = 0; SetArea(pts); g_draft.clear(); g_pick = false; return;
                    }
                    snprintf(buf, sizeof(buf), "%s", T("Клик — размер фигуры   (ПКМ — отмена)"));
                    goto shapeTip;
                }
                DrawPolyline(dl, line, yellow, 2.5f);
                if (ImGui::IsMouseClicked(0) && fabsf(hit.x - a.x) > 20 && fabsf(hit.z - a.z) > 20) {
                    std::vector<V3> pts; for (auto& p : c) pts.push_back({ p.x, eng::TerrainHeight(p.x, p.z), p.z });
                    SetArea(pts); g_draft.clear(); g_pick = false; return;
                }
            } else if (ok && ImGui::IsMouseClicked(0)) g_draft.push_back(hit);
            snprintf(buf, sizeof(buf), "%s", g_pickShape == 4 ? T("Клик — где поставить фигуру   (ПКМ — отмена)") : g_draft.empty() ? (g_pickShape == 2 ? T("Клик — центр круга   (ПКМ — отмена)") : T("Клик — первый угол прямоугольника   (ПКМ — отмена)")) : T("Клик — противоположный угол"));
            shapeTip:;
        } else {                        // brush: hold the left button and paint, Enter or the button "Готово" closes
            if (ok) {
                std::vector<V3> ring;
                for (int k = 0; k <= 32; ++k) { float a = k * 6.2832f / 32; V3 w{ hit.x + cosf(a) * g_brushR, 0, hit.z + sinf(a) * g_brushR }; w.y = eng::TerrainHeight(w.x, w.z) + 0.3f; ring.push_back(w); }
                DrawPolyline(dl, ring, IM_COL32(120, 200, 255, 255), 2.0f);
                if (ImGui::IsMouseDown(0)) {
                    int r = (int)ceilf(g_brushR / 5);
                    int ci = (int)floorf(hit.x / 5), cj = (int)floorf(hit.z / 5);
                    for (int dj = -r; dj <= r; ++dj) for (int di = -r; di <= r; ++di) {
                        if ((di * di + dj * dj) * 25.0f > g_brushR * g_brushR) continue;
                        std::pair<int, int> c{ ci + di, cj + dj };
                        if (std::find(g_brushCells.begin(), g_brushCells.end(), c) == g_brushCells.end() && g_brushCells.size() < 400000) g_brushCells.push_back(c);
                    }
                }
            }
            // painted cells
            ImVec2 s;
            for (size_t k = 0; k < g_brushCells.size(); k += std::max<size_t>(1, g_brushCells.size() / 6000)) {
                V3 w{ g_brushCells[k].first * 5.0f + 2.5f, 0, g_brushCells[k].second * 5.0f + 2.5f }; w.y = eng::TerrainHeight(w.x, w.z) + 0.3f;
                if (Proj(w, s)) dl->AddRectFilled(ImVec2(s.x - 1.5f, s.y - 1.5f), ImVec2(s.x + 1.5f, s.y + 1.5f), IM_COL32(120, 200, 255, 160));
            }
            static bool entWas = false; bool entNow = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;   // the game may eat the key before ImGui sees it
            bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) || (entNow && !entWas);
            entWas = entNow;
            if (enter && !g_brushCells.empty()) { FinishBrush(); return; }
            snprintf(buf, sizeof(buf), "%s", T("Зажмите ЛКМ и закрашивайте участок, Enter — готово   (ПКМ — отмена)"));
        }
        ImVec2 tp(io.MousePos.x + 18, io.MousePos.y + 18), ts = ImGui::CalcTextSize(buf);
        dl->AddRectFilled(ImVec2(tp.x - 5, tp.y - 3), ImVec2(tp.x + ts.x + 5, tp.y + ts.y + 3), IM_COL32(0, 0, 0, 190), 4);
        dl->AddText(tp, IM_COL32(255, 255, 255, 255), buf);
        return;
    }
    // right button and Enter read from the OS too: the game takes them before ImGui sees them (user 2026-12-05:
    // "I press RMB / Enter and nothing happens")
    static bool rmbWas = false, entWasP = false;
    const bool rmbNow = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0, entNowP = (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0;
    const bool rmb = ImGui::IsMouseClicked(1) || (rmbNow && !rmbWas), enterP = ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) || (entNowP && !entWasP);
    rmbWas = rmbNow; entWasP = entNowP;
    if (rmb) {
        if (g_draft.empty()) { g_pick = false; g_pickShape = 0; return; }
        g_draft.pop_back();
    }
    V3 hit;
    bool ok = !io.WantCaptureMouse && eng::ScreenToTerrain(io.MousePos.x, io.MousePos.y, io.DisplaySize.x, io.DisplaySize.y, hit);
    if (ok) hit.y += 0.3f;

    std::vector<V3> line;
    for (size_t i = 0; i < g_draft.size(); ++i) {
        const V3& p = g_draft[i]; const V3& q = (i + 1 < g_draft.size()) ? g_draft[i + 1] : hit;
        if (i + 1 == g_draft.size() && !ok) break;
        int n = std::max(1, (int)(sqrtf((q.x - p.x) * (q.x - p.x) + (q.z - p.z) * (q.z - p.z)) / 10.0f));
        for (int k = 0; k <= n; ++k) {
            V3 w{ p.x + (q.x - p.x) * k / n, 0, p.z + (q.z - p.z) * k / n };
            w.y = eng::TerrainHeight(w.x, w.z) + 0.3f;
            line.push_back(w);
        }
    }
    DrawPolyline(dl, line, yellow, 2.5f);
    bool nearFirst = false; ImVec2 s;
    for (size_t i = 0; i < g_draft.size(); ++i) if (Proj(g_draft[i], s)) {
        bool first = i == 0;
        if (first && g_draft.size() >= 3 && fabsf(s.x - io.MousePos.x) < 16 && fabsf(s.y - io.MousePos.y) < 16) nearFirst = true;
        dl->AddCircleFilled(s, first ? (nearFirst ? 10.0f : 7.0f) : 4.5f, first ? IM_COL32(255, 120, 40, 255) : yellow);
    }

    char buf[200];
    if (g_draft.empty()) snprintf(buf, sizeof(buf), T("Клик — первая точка контура   (ПКМ — отмена)"));
    else if (g_draft.size() < 3) snprintf(buf, sizeof(buf), T("Клик — следующая точка   (ПКМ — убрать последнюю)"));
    else snprintf(buf, sizeof(buf), nearFirst ? T("Клик — замкнуть контур") : T("Клик — точка, клик по первой точке или Enter — замкнуть   (ПКМ — убрать последнюю)"));
    if (g_pickShape == 3 && g_draft.size() >= 2) snprintf(buf, sizeof(buf), "%s", T("Клик — следующая точка линии, Enter — готово   (ПКМ — убрать последнюю)"));
    ImVec2 tp(io.MousePos.x + 18, io.MousePos.y + 18), ts = ImGui::CalcTextSize(buf);
    dl->AddRectFilled(ImVec2(tp.x - 5, tp.y - 3), ImVec2(tp.x + ts.x + 5, tp.y + ts.y + 3), IM_COL32(0, 0, 0, 190), 4);
    dl->AddText(tp, IM_COL32(255, 255, 255, 255), buf);

    bool close = g_draft.size() >= (g_pickShape == 3 ? 2u : 3u) && (enterP || (g_pickShape != 3 && nearFirst && ImGui::IsMouseClicked(0)));
    if (close) { g_pickShape = 0; SetArea(g_draft); g_draft.clear(); g_pick = false; return; }
    if (ok && ImGui::IsMouseClicked(0) && g_draft.size() < 64) g_draft.push_back(hit);
}

// ---------- panel ----------
const char* MaterialName(const std::string& m) {
    if (m == "brick") return T("кирпич");
    if (m == "panels") return T("панели");
    if (m == "wood") return T("дерево");
    if (m == "concrete") return T("бетон");
    if (m == "steel") return T("сталь");
    return m.empty() ? "-" : m.c_str();
}

std::vector<int> g_houseOrder;      // catalog indices of residential buildings in display order
bool g_onlySelected = false;

// Building volume, m3: the game prices construction from the model (walls, roof), so the volume per resident is the
// honest yardstick of how much material and work a home costs.
float HouseVolume(const BuildingType& b) { return b.sx * b.sz * std::max(3.0f, b.height); }
int  g_resMin = 0, g_resMax = 1000; int g_matFilter = 0;   // house list filter: residents range, wall material
void SortHouses(ImGuiTableSortSpecs* specs) {
    const auto& all = catalog::All();
    if (g_houseOrder.empty())
        for (size_t i = 0; i < all.size(); ++i) if (all[i].category == "LIVING" && all[i].capacity > 0 && all[i].inMenu) g_houseOrder.push_back((int)i);
    if (!specs || specs->SpecsCount == 0) return;
    int col = specs->Specs[0].ColumnIndex;
    bool asc = specs->Specs[0].SortDirection == ImGuiSortDirection_Ascending;
    std::stable_sort(g_houseOrder.begin(), g_houseOrder.end(), [&](int x, int y) {
        const BuildingType& a = all[asc ? x : y]; const BuildingType& b = all[asc ? y : x];
        switch (col) {
            case 2: return a.capacity < b.capacity;
            case 3: return a.sx * a.sz < b.sx * b.sz;
            case 4: return a.quality < b.quality;
            case 5: return a.material < b.material;
            case 6: return a.style < b.style;
            case 7: return HouseVolume(a) / std::max(1, a.capacity) < HouseVolume(b) / std::max(1, b.capacity);
            default: return a.name < b.name;
        }
    });
}

void ToggleHouse(int i, bool sel) {
    if (sel && g_autoHouse) std::fill(g_houseSel.begin(), g_houseSel.end(), 0);   // the default pick goes away
    g_autoHouse = false;
    g_houseSel[i] = sel; g_dirty = true;
}
std::map<std::string, void*> g_icons;
void* Icon(const std::string& id) {
    auto it = g_icons.find(id);
    if (it != g_icons.end()) return it->second;
    std::wstring path = GameDir() + L"media_soviet\\editor\\tool_" + std::wstring(id.begin(), id.end()) + L".png";
    for (auto& bt : catalog::All()) if (bt.id == id && !bt.icon.empty()) { path = bt.icon; break; }   // DLC building: its own picture
    void* t = LoadIconTexture(path);
    g_icons[id] = t;
    return t;
}
// any picture of the game's interface (media_soviet/editor/<file>)
void* EdIcon(const char* file) {
    static std::map<std::string, void*> cache;
    auto it = cache.find(file); if (it != cache.end()) return it->second;
    std::string f = file;
    void* t = LoadIconTexture(GameDir() + L"media_soviet\\editor\\" + std::wstring(f.begin(), f.end()));
    cache[f] = t; return t;
}
// toolbar button face: the game's own picture over the drawn one (user, 2026-11-28: "icons from the game for
// everything"), the frame drawn again on top so the open state still shows
void ButtonGameIcon(ImDrawList* dl, ImVec2 p, float sz, const char* file, bool open, ImU32 openCol) {
    void* t = EdIcon(file); if (!t) return;
    dl->AddImageRounded((ImTextureID)(intptr_t)t, ImVec2(p.x + 3, p.y + 3), ImVec2(p.x + sz - 3, p.y + sz - 3), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 4);
    dl->AddRect(p, ImVec2(p.x + sz, p.y + sz), open ? openCol : IM_COL32(120, 92, 62, 255), 5, 0, open ? 3.0f : 1.5f);
}
bool g_houseIcons = true;
// Houses in the order of the game's build menu (tool table order), unknown ones at the end.
const std::vector<int>& MenuOrder() {
    static std::vector<int> order; static bool exact = false;
    if (order.empty() || !exact) {
        const auto& all = catalog::All();
        order.clear();
        for (size_t i = 0; i < all.size(); ++i) if (all[i].category == "LIVING" && all[i].capacity > 0 && all[i].inMenu) order.push_back((int)i);
        exact = eng::ToolOrder(all[order.empty() ? 0 : order[0]].id) >= 0 || eng::ToolOrder("hrusevka") >= 0;
        std::stable_sort(order.begin(), order.end(), [&](int x, int y) {
            int a = eng::ToolOrder(all[x].id), b = eng::ToolOrder(all[y].id);
            if ((a < 0) != (b < 0)) return b < 0;
            if (a != b) return a < b;
            return all[x].capacity < all[y].capacity;
        });
    }
    return order;
}
void HouseIconGrid(const std::function<bool(const BuildingType&)>& passes) {
    const auto& all = catalog::All();
    ImGui::TextDisabled(T("Как в меню стройки игры. Клик — выбрать / снять."));
    int shareSum = 0, nSel = 0;
    for (size_t i = 0; i < g_houseSel.size(); ++i) if (g_houseSel[i]) { shareSum += std::max(0, g_houseShare[i]); ++nSel; }
    float listH = std::min(34.0f * nSel + 30, 170.0f);
    ImGui::BeginChild("icons", ImVec2(0, std::max(120.0f, ImGui::GetContentRegionAvail().y - listH)), ImGuiChildFlags_Borders); WrapText();
    const float sz = 72, pad = 6;
    // a cell is the picture plus the button's own frame padding on both sides (icons were cut off at the right edge)
    const float cell = sz + 2 * ImGui::GetStyle().FramePadding.x;
    int perRow = std::max(1, (int)((ImGui::GetContentRegionAvail().x + pad) / (cell + pad)));
    int col = 0;
    for (int i : MenuOrder()) {
        const BuildingType& b = all[i];
        if (g_onlySelected && !g_houseSel[i]) continue;
        if (!passes(b)) continue;
        if (g_filter[0] && b.name.find(g_filter) == std::string::npos && b.id.find(g_filter) == std::string::npos) continue;
        if (col) ImGui::SameLine(0, pad);
        ImGui::PushID(i);
        bool sel = g_houseSel[i] != 0;
        void* tex = Icon(b.id);
        ImGui::PushStyleColor(ImGuiCol_Button, sel ? ImVec4(0.573f, 0.176f, 0.149f, 1) : ImVec4(0.85f, 0.80f, 0.70f, 1));
        bool click = tex ? ImGui::ImageButton("ic", (ImTextureID)(intptr_t)tex, ImVec2(sz, sz))
                         : ImGui::Button(b.name.c_str(), ImVec2(sz + 8, sz + 8));
        ImGui::PopStyleColor();
        if (click) ToggleHouse(i, !sel);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(T("%s\n%d жит. · %.0fx%.0f м · %s"), b.name.c_str(), b.capacity, b.sx, b.sz, MaterialName(b.material));
        ImGui::PopID();
        col = (col + 1) % perRow;
    }
    ImGui::EndChild();
    ImGui::Text(T("Выбрано домов: %d"), nSel);
    ImGui::BeginChild("sel", ImVec2(0, 0)); WrapText();
    for (size_t i = 0; i < g_houseSel.size(); ++i) if (g_houseSel[i]) {
        ImGui::PushID((int)i);
        if (void* t = Icon(all[i].id)) { ImGui::Image((ImTextureID)(intptr_t)t, ImVec2(26, 26)); FlowSameLine(); }
        ImGui::SetNextItemWidth(FitW(58));
        if (ImGui::DragInt("##share", &g_houseShare[i], 1.0f, 0, 100, "%d")) { g_houseShare[i] = std::clamp(g_houseShare[i], 0, 100); g_dirty = true; }
        ImGui::SetItemTooltip(T("Вес этого типа. Потяните мышью или дважды кликните и введите число.\nСправа — получившаяся доля среди домов района."));
        FlowSameLine(); ImGui::Text("%3d %%  %s — %d", shareSum > 0 ? (int)lroundf(100.0f * g_houseShare[i] / shareSum) : 0, all[i].name.c_str(), all[i].capacity);
        FlowSameLine(BtnW("x", true)); if (ImGui::SmallButton("x")) ToggleHouse((int)i, false);
        ImGui::PopID();
    }
    ImGui::EndChild();
}


// ===== Industry: production chain calculator =====
// Every factory / mine ini gives $PRODUCTION and $CONSUMPTION in tonnes per worker per day at full effect (see
// docs/industry.md). For a wanted amount per year the calculator picks a producer of the product, counts how many are
// needed, then does the same for each input until it reaches raw materials (mines) or products the player said he
// brings in from outside (import / own supply).
int  g_indProduct = -1;
float g_indPerYear = 10000;
struct ChainRow { int type; float count; int depth; float perDay; std::string res; };
// Per product of the chain (user, 2026-11-28: "pick or drop any link, amounts, game icons; my own mine, delivered by
// rail / road / conveyor; warehouses and intermediate storages"):
std::map<std::string, int> g_indPick;    // product -> producer picked by the player (catalog index); absent = the biggest
std::map<std::string, int> g_indMode;    // product -> 0 auto (belt where both ports exist, else trucks), 1 trucks,
                                         //            2 delivered from outside (not in the chain), 3 the player's own building
std::map<std::string, bool> g_indStore;  // product -> buffer warehouse at the zone street before its consumer
bool g_indStoreFinal = false;            // warehouse for the final product
int  g_indYear = 1980;                   // trucks on sale this year
int IndMode(const std::string& r) { auto it = g_indMode.find(r); return it == g_indMode.end() ? 0 : it->second; }
std::vector<std::string> IndProducts() {
    std::vector<std::string> v;
    for (auto& b : catalog::All()) for (auto& p : b.prod) if (std::find(v.begin(), v.end(), p.first) == v.end()) v.push_back(p.first);
    std::sort(v.begin(), v.end());
    return v;
}
// every building with workers that makes res, the biggest output per building first (per worker picked the scrap
// recycler waste_steel over the steel mill)
std::vector<int> IndProducers(const std::string& res) {
    const auto& all = catalog::All();
    std::vector<std::pair<float, int>> v;
    for (size_t i = 0; i < all.size(); ++i) {
        if (all[i].workers <= 0) continue;
        for (auto& p : all[i].prod) if (p.first == res) v.push_back({ p.second * all[i].workers, (int)i });
    }
    std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.first > b.first; });
    std::vector<int> out; for (auto& x : v) out.push_back(x.second);
    return out;
}
int IndProducer(const std::string& res) {
    auto list = IndProducers(res);
    auto it = g_indPick.find(res);
    if (it != g_indPick.end() && std::find(list.begin(), list.end(), it->second) != list.end()) return it->second;
    return list.empty() ? -1 : list[0];
}
// how the game carries a product (vehicles' $RESOURCE_TRANSPORT_TYPE, storages' $STORAGE)
std::string IndCargo(const std::string& r) {
    static const std::map<std::string, std::string> m = {
        { "rawcoal", "GRAVEL" }, { "coal", "GRAVEL" }, { "rawiron", "GRAVEL" }, { "iron", "GRAVEL" }, { "rawgravel", "GRAVEL" },
        { "gravel", "GRAVEL" }, { "rawbauxite", "GRAVEL" }, { "bauxite", "GRAVEL" }, { "uranium", "GRAVEL" }, { "waste_gravel", "GRAVEL" },
        { "steel", "OPEN" }, { "boards", "OPEN" }, { "wood", "OPEN" }, { "bricks", "OPEN" }, { "prefabpanels", "OPEN" },
        { "aluminium", "OPEN" }, { "waste_steel", "OPEN" }, { "waste_aluminium", "OPEN" },
        { "oil", "OIL" }, { "fuel", "OIL" }, { "bitumen", "OIL" }, { "kerosene", "OIL" }, { "fertiliser_liquid", "OIL" },
        { "cement", "CEMENT" }, { "alumina", "CEMENT" }, { "concrete", "CONCRETE" }, { "asphalt", "CONCRETE" },
        { "meat", "COOLER" }, { "livestock", "LIVESTOCK" } };
    auto it = m.find(r);
    return it == m.end() ? "COVERED" : it->second;
}
int IndStorageFor(const std::string& r) {
    std::string c = IndCargo(r), id = c == "GRAVEL" ? "storage_rumble_small" : c == "OPEN" ? "warehouse_open" : c == "OIL" ? "oil_storage3"
        : c == "CEMENT" ? "storage_cement" : c == "COOLER" ? "storage_meat" : c == "LIVESTOCK" ? "livestock_storage" : c == "COVERED" ? "warehouse_covered_combined" : "";
    const auto& all = catalog::All();
    for (size_t i = 0; i < all.size(); ++i) if (all[i].id == id) return (int)i;
    return -1;
}
void* ResIcon(const std::string& res) {      // media_soviet/resources/<res>.png
    static std::map<std::string, void*> cache;
    auto it = cache.find(res); if (it != cache.end()) return it->second;
    void* t = LoadIconTexture(GameDir() + L"media_soviet\\resources\\" + std::wstring(res.begin(), res.end()) + L".png");
    cache[res] = t; return t;
}
// cargo trucks of the game (road vehicles with a cargo $RESOURCE_TRANSPORT_TYPE)
struct IndTruck { std::string name, cargo; int cap = 0; float speed = 0; int y1 = 0, y2 = 9999; };
const std::vector<IndTruck>& IndTrucks() {
    static std::vector<IndTruck> v; static int gen = -1;
    if (gen == i18n::gen) return v;
    gen = i18n::gen; v.clear();                 // names in the interface language: re-read after a language change
    std::wstring media = GameDir() + L"media_soviet\\";
    std::vector<std::wstring> dirs = { L"vehicles" };
    for (int d = 2; d <= 5; ++d) dirs.push_back(L"dlc" + std::to_wstring(d) + L"\\vehicles");
    for (auto& dn : dirs) {
        WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((media + dn + L"\\*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
            FILE* f = _wfopen((media + dn + L"\\" + fd.cFileName + L"\\script.ini").c_str(), L"rb");
            if (!f) continue;
            IndTruck t; bool road = false, excl = false; int nameId = -1; char line[512];
            while (fgets(line, sizeof(line), f)) {
                char key[96] = ""; if (sscanf(line, " $%95s", key) != 1) continue;
                const char* rest = line + strcspn(line, " \t"); while (*rest == ' ' || *rest == '\t') ++rest;
                std::string k = key;
                if (k == "TYPE") road = strstr(rest, "VEHICLETYPE_ROAD") != nullptr;
                else if (k == "NAME") nameId = atoi(rest);
                else if (k == "RESOURCE_CAPACITY") t.cap = atoi(rest);
                else if (k == "MOVEMENT_SPEED") t.speed = (float)atof(rest);
                else if (k == "RESOURCE_TRANSPORT_TYPE") { const char* p = strstr(rest, "RESOURCE_TRANSPORT_"); if (p) { char c[48] = ""; sscanf(p + 19, "%47[A-Z_]", c); t.cargo = c; } }
                else if (k == "AVAILABLE") sscanf(rest, "%d %d", &t.y1, &t.y2);
                else if (k == "PURCHASE_EXCLUDE") excl = true;
            }
            fclose(f);
            if (!road || excl || t.cap <= 0 || t.cargo.empty() || t.cargo == "PASSANGER") continue;
            t.name = nameId >= 0 ? catalog::GameText(nameId) : "";
            if (t.name.empty()) t.name = WideToUtf8(fd.cFileName);
            v.push_back(t);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    Log("industry: %d cargo trucks read", (int)v.size());
    return v;
}
// trucks for perDay tonnes over km kilometres one way: the biggest truck of the right kind on sale in g_indYear;
// a round trip = there and back at 70 % of top speed + 1 h of loading and unloading, trucks work 20 h a day
std::string IndTruckPlan(const std::string& res, float perDay, float km) {
    const IndTruck* best = nullptr; std::string c = IndCargo(res);
    for (auto& t : IndTrucks()) if (t.cargo == c && t.y1 <= g_indYear && t.y2 >= g_indYear && (!best || t.cap > best->cap)) best = &t;
    if (!best) return std::string(T("нет грузовиков для этого груза в этом году"));
    float trip = 2 * km / std::max(10.0f, best->speed * 0.7f) + 1.0f, perTruck = best->cap * 20.0f / trip;
    int n = (int)ceilf(perDay / std::max(0.1f, perTruck));
    char b[200]; snprintf(b, sizeof(b), T("%d × %s (%d т, %.0f км/ч), круг %.1f ч"), n, best->name.c_str(), best->cap, best->speed, trip);
    return b;
}
bool IndZoneCentre(V3& c);                   // industry.inl: the outlined zone's centre
// the nearest building of type t that already stands (the player's own mine), distance in km from the zone (or the view)
bool IndOwnSource(int t, V3& at, float& km) {
    if (t < 0) return false;
    V3 c; if (!IndZoneCentre(c) && !ViewCentre(c)) return false;
    std::vector<eng::WorldBld> world; eng::ListBuildings(world);
    float bd = 1e18f; const std::string& id = catalog::All()[t].id;
    for (auto& w : world) {
        if (w.id != id && w.id != "MIRRORZ_" + id) continue;
        float d = hypotf(w.pos.x - c.x, w.pos.z - c.z);
        if (d < bd) { bd = d; at = w.pos; }
    }
    if (bd > 1e17f) return false;
    km = bd / 1000.0f;
    return true;
}
void IndChain(const std::string& res, float perDay, int depth, const std::vector<std::string>& prods, std::vector<ChainRow>& out) {
    if (depth > 8 || perDay <= 0) return;
    if (depth > 0 && IndMode(res) >= 2) { out.push_back({ -1, 0, depth, perDay, res }); return; }   // brought in: not in the chain
    int t = IndProducer(res);
    if (t < 0) { out.push_back({ -1, 0, depth, perDay, res }); return; }
    const BuildingType& b = catalog::All()[t];
    float per = 0; for (auto& p : b.prod) if (p.first == res) per = p.second * b.workers;
    float n = per > 0 ? perDay / per : 0;
    out.push_back({ t, n, depth, perDay, res });
    for (auto& c : b.cons) IndChain(c.first, c.second * b.workers * n, depth + 1, prods, out);
}
void IndZoneUi();
void TabIndustry() {
    const auto& all = catalog::All();
    static std::vector<std::string> prods = IndProducts();
    ImGui::TextWrapped("%s", T("Цепочка производства по данным игры: сколько заводов, рабочих и сырья нужно на заданный выпуск в год. Для каждого звена выберите завод (если их несколько), как везти сырьё и нужен ли склад."));
    if (g_indProduct < 0) for (size_t i = 0; i < prods.size(); ++i) if (prods[i] == "steel") g_indProduct = (int)i;
    ImGui::SetNextItemWidth(FitW(220));
    if (ImGui::BeginCombo(NL(T("продукт")), g_indProduct >= 0 ? prods[g_indProduct].c_str() : "-")) {
        for (size_t i = 0; i < prods.size(); ++i) {
            if (void* ic = ResIcon(prods[i])) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(18, 18)); FlowSameLine(); }
            if (ImGui::Selectable(prods[i].c_str(), (int)i == g_indProduct)) g_indProduct = (int)i;
        }
        ImGui::EndCombo();
    }
    FlowSameLine(); ImGui::SetNextItemWidth(FitW(130));
    ImGui::InputFloat(NL(T("т в год")), &g_indPerYear, 1000, 10000, "%.0f");
    g_indPerYear = std::max(0.0f, g_indPerYear);
    FlowSameLine(); ImGui::SetNextItemWidth(FitW(90));
    ImGui::InputInt(NL(T("год")), &g_indYear, 0); g_indYear = std::clamp(g_indYear, 1900, 2100);
    ImGui::SetItemTooltip("%s", T("Год для выбора грузовиков, которые продаются."));
    if (g_indProduct < 0) return;
    std::vector<ChainRow> rows;
    IndChain(prods[g_indProduct], g_indPerYear / 365.0f, 0, prods, rows);
    int workers = 0; float mw = 0;
    struct TruckLine { std::string res; float perDay, km; bool own, found; };
    std::vector<TruckLine> trucks;
    const char* modes[4] = { T("авто: лента или грузовики"), T("грузовики"), T("привоз (не строить)"), T("своё здание") };
    if (ImGui::BeginTable("chain", 6, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY, ImVec2(0, std::max(160.0f, ImGui::GetContentRegionAvail().y - 360)))) {
        ImGui::TableSetupColumn(T("что"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(T("т в сутки"), ImGuiTableColumnFlags_WidthFixed, 66);
        ImGui::TableSetupColumn(T("зданий"), ImGuiTableColumnFlags_WidthFixed, 66);
        ImGui::TableSetupColumn(T("рабочих"), ImGuiTableColumnFlags_WidthFixed, 56);
        ImGui::TableSetupColumn(T("доставка"), ImGuiTableColumnFlags_WidthFixed, 150);
        ImGui::TableSetupColumn(T("склад"), ImGuiTableColumnFlags_WidthFixed, 44);
        ImGui::TableHeadersRow();
        for (size_t k = 0; k < rows.size(); ++k) {
            const ChainRow& c = rows[k];
            ImGui::PushID((int)k);
            ImGui::TableNextRow(); ImGui::TableNextColumn();
            ImGui::Indent(c.depth * 14.0f);
            if (void* ic = ResIcon(c.res)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(20, 20)); FlowSameLine(); }
            if (c.type >= 0) {
                if (void* tex = Icon(all[c.type].id)) { ImGui::Image((ImTextureID)(intptr_t)tex, ImVec2(20, 20)); FlowSameLine(); }
                auto list = IndProducers(c.res);
                if (list.size() > 1) {           // another building that makes the same (alternative recipe)
                    ImGui::SetNextItemWidth(std::max(120.0f, ImGui::GetContentRegionAvail().x - 70));
                    std::string cur = all[c.type].name + " → " + c.res;
                    if (ImGui::BeginCombo("##prod", cur.c_str())) {
                        for (int t : list) {
                            std::string lab = all[t].name; char extra[64];
                            float per = 0; for (auto& p : all[t].prod) if (p.first == c.res) per = p.second * all[t].workers;
                            snprintf(extra, sizeof(extra), T("  (%.0f т/сут, %d раб.)"), per, all[t].workers);
                            if (ImGui::Selectable((lab + extra).c_str(), t == c.type)) g_indPick[c.res] = t;
                        }
                        ImGui::EndCombo();
                    }
                } else ImGui::Text("%s → %s", all[c.type].name.c_str(), c.res.c_str());
            } else ImGui::TextColored(ImVec4(0.55f, 0.3f, 0.1f, 1), "%s (%s)", c.res.c_str(), IndMode(c.res) == 3 ? T("своё здание") : T("привоз / своя добыча"));
            ImGui::Unindent(c.depth * 14.0f);
            ImGui::TableNextColumn(); ImGui::Text("%.1f", c.perDay);
            ImGui::TableNextColumn(); if (c.type >= 0) ImGui::Text("%.2f→%d", c.count, (int)ceilf(c.count - 0.01f));
            ImGui::TableNextColumn();
            if (c.type >= 0) {
                int w = (int)ceilf(c.count - 0.01f) * all[c.type].workers; workers += w;
                mw += ceilf(c.count - 0.01f) * std::max(all[c.type].powerLoad, all[c.type].workers * all[c.type].powerPerWorker);   // the game's load formula (docs/mechanics.md 4.4); the per-worker key alone gave 0.0 for food
                ImGui::Text("%d", w);
            }
            ImGui::TableNextColumn();
            if (c.depth > 0) {
                int m = IndMode(c.res);
                ImGui::SetNextItemWidth(-1);
                if (ImGui::Combo("##mode", &m, modes, 4)) g_indMode[c.res] = m;
                ImGui::SetItemTooltip("%s", T("Авто — лента, если у поставщика есть выход на конвейер, а у завода вход; иначе грузовики.\nГрузовики — поставщик встаёт у улицы, грузовики возят напрямую (у обоих зданий есть стоянки погрузки).\nПривоз — звено не строится (ж/д, импорт, другой район).\nСвоё здание — уже стоящее здание игрока: мод находит ближайшее и считает грузовики."));
                bool truck = m == 1 || m == 3;
                if (m == 0 && c.type >= 0) {     // auto: trucks when the supplier has no belt output
                    bool out = false; for (auto& cn : all[c.type].conns) out |= cn.kind == 13;
                    truck = !out;
                }
                if (truck) {
                    float km = 1.0f; bool found = true;
                    if (m == 3) { V3 at; int t = IndProducer(c.res); found = IndOwnSource(t, at, km); }
                    trucks.push_back({ c.res, c.perDay, km, m == 3, found });
                }
            }
            ImGui::TableNextColumn();
            if (c.depth > 0) { bool st = g_indStore[c.res]; if (ImGui::Checkbox("##st", &st)) g_indStore[c.res] = st; ImGui::SetItemTooltip("%s", T("Буферный склад этого груза у улицы зоны (тип склада — по виду груза).")); }
            else { ImGui::Checkbox("##stf", &g_indStoreFinal); ImGui::SetItemTooltip("%s", T("Склад готовой продукции у улицы зоны.")); }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    for (auto& c : rows) if (c.type < 0 && c.res == "plants" && IndMode(c.res) != 2) {   // crops: fields + farms (industry.inl)
        int nF = std::clamp((int)ceilf(c.perDay * 365.0f / 450.0f), 1, 12);
        ImGui::TextWrapped(T("Урожай в промзоне: %d средних полей и %d средних совхозов (оценка ~450 т с поля в год)"), nF, (nF + 2) / 3);
        break;
    }
    ImGui::Text(T("Всего рабочих %d  ·  электричество ≈ %.1f МВт"), workers, mw);
    if (mw > 0) ImGui::TextDisabled(T("в зону: подстанций %d (по 2,5 МВт), трансформаторов %d (19 МВт), провода от трансформатора к подстанциям"),
                                    std::max(1, (int)ceilf(mw / 2.25f)), std::max(1, (int)ceilf(mw / 17.1f)));
    if (g_plan.capacity > 0) ImGui::Text(T("Свободных рабочих в спланированном районе ≈ %d"), std::max(0, (int)(g_plan.capacity * 0.95f * 0.6f) - g_plan.jobs));
    if (!trucks.empty()) {
        ImGui::SeparatorText(T("Грузовики"));
        for (auto& t : trucks) {
            if (void* ic = ResIcon(t.res)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(18, 18)); FlowSameLine(); }
            if (t.own && !t.found) { ImGui::TextColored(ImVec4(0.65f, 0.1f, 0.1f, 1), T("%s: своё здание не найдено на карте — поставьте его"), t.res.c_str()); continue; }
            ImGui::TextWrapped(T("%s, %.0f т/сут, %.1f км%s: %s"), t.res.c_str(), t.perDay, t.km, t.own ? T(" (своё здание)") : T(" (внутри зоны)"), IndTruckPlan(t.res, t.perDay, t.km).c_str());
        }
        ImGui::TextDisabled("%s", T("В промзону ставится гараж для грузовиков; маршруты грузовикам игрок задаёт сам."));
    }
    IndZoneUi();
}

// ===== Parks: decoration for the district =====
bool g_parks = true;
void TabParks() {
    ImGui::TextWrapped("%s", T("Парки и благоустройство: памятники, фонтаны, аттракционы и площадки берутся из вкладки «Службы» (строки «Памятник», «Фонтан», «Парк», спорт). Здесь — сколько их на жителей."));
    SportModeCombo();
    for (auto& s : g_services) {
        std::string c = s.category;
        if (c != "MONUMENT" && c != "ATTRACTION" && c != "SPORT") continue;
        ImGui::PushID((int)(&s - g_services.data()));
        if (ImGui::Checkbox(T(s.label), &s.enabled)) g_dirty = true;
        ImGui::SameLine(260); ImGui::SetNextItemWidth(FitW(120));
        if (ImGui::InputInt(NL(T("на N жит.")), &s.perResidents, 500)) { s.perResidents = std::clamp(s.perResidents, 100, 100000); g_dirty = true; }
        ImGui::PopID();
    }
}

// ===== Settings =====
void TabSettings() {
    ImGui::SetNextItemWidth(FitW(200));
    if (ImGui::BeginCombo("Language / Язык", i18n::NativeName(i18n::lang))) {
        for (int l = 0; l < i18n::COUNT; ++l)
            if (ImGui::Selectable(i18n::NativeName(l), l == i18n::lang)) { i18n::SetLang(l); SettingsSave(); g_dirty = true; }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip(T("Язык интерфейса и названий зданий (названия берутся из файлов игры)."));
    {   // applied when the slider is let go: scaling while dragging would move it from under the mouse
        static int drag = 0;
        const float screenH = ImGui::GetIO().DisplaySize.y * ImGui::GetIO().DisplayFramebufferScale.y;
        int pct = drag ? drag : (int)lroundf(ui::Scale(screenH) * 100);
        ImGui::SetNextItemWidth(FitW(200));
        if (ImGui::SliderInt(NL(T("Размер интерфейса")), &pct, 75, 200, "%d %%")) drag = pct;
        if (ImGui::IsItemDeactivatedAfterEdit()) { g_uiScalePct = pct; SettingsSave(); }
        if (ImGui::IsItemDeactivated()) drag = 0;
        bool automatic = g_uiScalePct == 0;
        if (ImGui::Checkbox(T("по разрешению экрана"), &automatic)) { g_uiScalePct = automatic ? 0 : pct; SettingsSave(); }
    }
    ImGui::SeparatorText(T("Жильё"));
    if (ImGui::Checkbox(T("расставлять остановки автоматически"), &g_autoStops) && g_autoStops) { g_stops.resize(1); g_dirty = true; }
    ImGui::SeparatorText(T("Данные игры"));
    if (ImGui::Button(T("Перечитать местность и постройки игры"))) { g_rast.valid = false; g_dirty = true; }
    ImGui::SetItemTooltip(T("Мод читает рельеф, здания и дороги участка один раз; после своих построек нажмите это."));
}

void TabArea() {
    ImGui::SeparatorText(T("Территория"));
    ImGui::BeginDisabled(!eng::Ready());
    {   const char* names[3] = { T("Прямоугольник"), T("Многоугольник"), T("Кисть") };
        for (int t = 0; t < 3; ++t) {
            if (t) FlowSameLine(118 + 4);
            bool active = g_pick && !g_pickPark && !g_pickInd && !g_pickZone && g_drawTool == t;
            if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.573f, 0.176f, 0.149f, 1));
            if (ImGui::Button(active ? T("Отмена") : names[t], ImVec2(118, 0))) { g_pick = !active; g_pickPark = false; g_pickInd = false; g_pickZone = false; g_drawTool = t; g_draft.clear(); g_brushCells.clear(); }
            if (active) ImGui::PopStyleColor();
        }
        if (g_drawTool == 2) {
            ImGui::SetNextItemWidth(FitW(160)); ImGui::SliderFloat(NL(T("радиус кисти, м")), &g_brushR, 10, 150, "%.0f");
            if (g_pick && !g_brushCells.empty()) { FlowSameLine(BtnW(T("Готово"), true)); if (ImGui::SmallButton(T("Готово"))) FinishBrush(); }
        }
    }
    ImGui::EndDisabled();
    FlowSameLine(BtnW(T("Сбросить"), true));
    if (g_area.ok) {
        ImGui::Text(T("%.1f га, %d точек"), g_area.sqm / 10000.0f, (int)g_area.pts.size());
        FlowSameLine(BtnW(T("Сбросить"), true));
        if (ImGui::SmallButton(T("Сбросить"))) { g_area.ok = false; g_dirty = g_areaChanged = true; }
        FlowSameLine(BtnW(T("К плану"), true));
        if (ImGui::SmallButton(T("К плану"))) {      // the view flies to the middle of the area
            V3 c{ 0, 0, 0 }; for (auto& p : g_area.pts) { c.x += p.x / g_area.pts.size(); c.z += p.z / g_area.pts.size(); }
            V3 now;
            (void)now; ViewGoTo(c.x, c.z);   // height stays: the old -187 m drop threw the view about
        }
        ImGui::SetItemTooltip(T("Перенести камеру к участку плана."));
    } else ImGui::TextDisabled(T("участок не выбран"));
    ImGui::TextDisabled(T("Кликайте по карте углы района любой формы, замкните кликом по первой точке."));
    ImGui::SetNextItemWidth(FitW(220));
    if (ImGui::Checkbox(T("выровнять сетку по дорогам игры"), &g_alignRoads) && g_area.ok) { BuildFrame(g_area, true); g_dirty = g_areaChanged = true; }
    ImGui::SetItemTooltip(T("Улицы плана идут вдоль дорог, которые уже есть в игре, главная улица ложится на самую длинную из них."));
    if (g_alignRoads && g_area.ok) { FlowSameLine(); if (g_alignedTo) ImGui::TextDisabled(T("по %d отрезкам дорог"), g_alignedTo); else ImGui::TextDisabled(T("дорог игры рядом нет")); }
    if (ImGui::SliderFloat(NL(T("поворот застройки, °")), &g_angle, -90.0f, 90.0f, "%.0f") && g_area.ok) {
        BuildFrame(g_area, true); g_dirty = g_areaChanged = true;
    }

    ImGui::SeparatorText(T("Рельеф"));
    ImGui::Checkbox(T("показывать крутые склоны (оранжевый > 12 %, красный > 25 %)"), &g_showSlope);
    ImGui::Checkbox(T("показывать выравнивание: объёмные здания и жёлтые линии среза / насыпи"), &g_showLevel);
    ImGui::SetNextItemWidth(FitW(220));
    if (ImGui::SliderFloat(NL(T("допустимый перепад под зданием, м")), &g_maxDiff, 0.5f, 12.0f, "%.1f")) g_dirty = true;

    ImGui::SeparatorText(T("Население"));
    ImGui::SetNextItemWidth(FitW(220));
    if (ImGui::InputInt(NL(T("жителей")), &g_population, 100, 1000)) { g_population = std::clamp(g_population, 10, 200000); g_dirty = true; }
    {   // all residents, or the free ones (user, 2026-11-30): those working in the district's own shops and services
        // (3.1 people per workplace round the clock) are added on top, from the last plan's share of jobs
        const char* pm[] = { T("всего жителей"), T("свободных (без работающих в службах района × 3,1)") };
        ImGui::SetNextItemWidth(FitW(320));
        if (ImGui::Combo(NL(T("число выше — это")), &g_popMode, pm, 2)) g_dirty = true;
        if (g_popMode == 1) ImGui::TextDisabled(T("План на ~%d жителей: %d свободных + работающие в службах района"), EffPopulation(), g_population);
    }
    ImGui::SetNextItemWidth(FitW(220));
    if (ImGui::SliderInt(NL(T("плотность застройки, %")), &g_density, 0, 100)) g_dirty = true;
    ImGui::SetItemTooltip(T("Сжимает промежутки между зданиями (14 → 3 м) и полосы дорожек между рядами (9 → 5 м).\nНа большой плотности игре может не хватить места под площадки у входов."));
    {   const char* lays[] = { T("авто (по размеру домов)"), T("деревня / пригород: дома вдоль улиц"), T("микрорайоны: кварталы с дворами"), T("параллельные полосы"), T("кварталы по периметру: дома по краю, двор под школу, сад и сквер") };
        ImGui::SetNextItemWidth(FitW(320));
        if (ImGui::Combo(NL(T("тип застройки")), &g_layout, lays, IM_ARRAYSIZE(lays))) g_dirty = true;
        if (g_layout == 4) {
            bool have = false; for (auto& t : catalog::All()) if (t.lshape && t.category == "LIVING") have = true;
            ImGui::BeginDisabled(!have);
            if (ImGui::Checkbox(T("угловые секции (Г-образные дома на углах кварталов)"), &g_cornerSections)) g_dirty = true;
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("%s", have ? T("На тесном участке угловые секции забирают место у рядов — снимите галочку, если жители не помещаются.") : T("В игре нет Г-образных домов (нужно DLC с угловыми секциями)."));
        }
        ImGui::SetItemTooltip(T("Деревня — улицы через две глубины участка, дома с обеих сторон фасадом к улице, службы раскиданы равномерно.\nМикрорайоны — для многоэтажек: кварталы, дома по краю, во дворах школы и сады."));
    }
    if (ImGui::Checkbox(T("своя котельная (а не только тепловые пункты)"), &g_boiler)) g_dirty = true;
    ImGui::SetItemTooltip(T("Малая котельная встаёт на участке дальше всего от центра (дым подальше от жилья), от неё тянется труба к тепловым пунктам."));
    if (ImGui::Checkbox(T("дорога по периметру зоны"), &g_ringRoad)) g_dirty = true;
    if (g_ringRoad) {
        const char* rc[2] = { T("мягкие углы (дуга)"), T("перекрёсток с усиками") };
        ImGui::Indent(); ImGui::SetNextItemWidth(FitW(220));
        if (ImGui::Combo(NL(T("углы кольца")), &g_ringCorners, rc, 2)) g_dirty = true;
        ImGui::Unindent();
    }
    ImGui::SetItemTooltip(T("Улица вдоль всей границы участка (режим «деревня»); улицы внутри примыкают к ней."));
    // "кварталы со двором" (g_courtyards) is not offered yet: in game it held 441 of 600 residents, 25 entrances
    // unjoined (2026-11-29) - only through the debug flag DistrictPlanner.court
    if (ImGui::Checkbox(T("застроить весь участок"), &g_fillAll)) g_dirty = true;
    ImGui::SetItemTooltip(T("Дома ставятся, пока помещаются, без оглядки на число жителей выше."));
    if (ImGui::Checkbox(T("зеркалить часть домов"), &g_houseMirror)) { HouseSeedCompose(); g_dirty = true; }
    ImGui::SetItemTooltip("%s", T("Примерно каждый второй ряд домов (выбор по сиду) ставится зеркально — вход остаётся к дорожке, улица выглядит разнообразнее."));
    ImGui::SetNextItemWidth(FitW(160));
    if (ImGui::SliderInt(NL(T("доворот домов, °")), &g_houseTilt, 0, 5)) { HouseSeedCompose(); g_dirty = true; }
    ImGui::SetItemTooltip("%s", T("Каждый дом поворачивается на случайный угол до заданного (по сиду), насколько позволяет его участок. 0 — ровные ряды."));
    ImGui::TextUnformatted(T("сид застройки")); FlowSameLine();
    if (SeedRow("house", g_houseSeedText, sizeof(g_houseSeedText), HouseSeedCompose, HouseSeedParse, g_houseSeed)) g_dirty = true;
    ImGui::SetItemTooltip("%s", T("H-0 — обычный порядок. Другой номер перемешивает, какой дом и какая служба где стоит (при нескольких типах домов)."));

    ImGui::SeparatorText(T("Выбранные дома"));
    const auto& all = catalog::All();
    int n = 0;
    for (size_t i = 0; i < g_houseSel.size(); ++i) if (g_houseSel[i]) {
        ImGui::BulletText(T("%s — %d жит."), all[i].name.c_str(), all[i].capacity); ++n;
    }
    if (!n) ImGui::TextColored(ImVec4(0.65f, 0.1f, 0.1f, 1), T("Не выбрано ни одного дома — откройте вкладку «Дома»."));
}
// STYLE_FLAG of the building ini -> interface language
static const char* StyleName(const std::string& s) {
    if (s.empty()) return "-";
    if (s == "brutalism") return T("брутализм");
    if (s == "functionalism") return T("функционализм");
    if (s == "modernism") return T("модернизм");
    if (s == "modern_industry") return T("современная промышленность");
    return s.c_str();
}

void TabHouses() {
    const auto& all = catalog::All();
    ImGui::SetNextItemWidth(FitW(200));
    ImGui::InputTextWithHint("##filter", T("поиск по названию"), g_filter, sizeof(g_filter));
    FlowSameLine(CheckW(T("только выбранные"))); ImGui::Checkbox(T("только выбранные"), &g_onlySelected);
    // filter: how many residents, which wall material (the material decides what the building site needs)
    ImGui::SetNextItemWidth(FitW(220));
    ImGui::DragIntRange2(T("жителей в доме"), &g_resMin, &g_resMax, 1.0f, 0, 1000, T("от %d"), T("до %d"));
    const char* mats[] = { T("любой материал"), T("кирпич"), T("панели"), T("дерево") };
    static const char* matKeys[] = { "", "brick", "panel", "wood" };
    FlowSameLine(); ImGui::SetNextItemWidth(FitW(150)); ImGui::Combo("##mat", &g_matFilter, mats, IM_ARRAYSIZE(mats));
    auto passes = [&](const BuildingType& b) {
        if (b.capacity < g_resMin || b.capacity > g_resMax) return false;
        if (g_matFilter > 0 && b.material.find(matKeys[g_matFilter]) == std::string::npos) return false;
        return true;
    };
    FlowSameLine(BtnW(T("Выбрать по фильтру"), true));
    if (ImGui::SmallButton(T("Выбрать по фильтру"))) {
        for (int i : g_houseOrder) if (passes(catalog::All()[i])) g_houseSel[i] = 1; else g_houseSel[i] = 0;
        g_autoHouse = false;
        g_dirty = true;
    }
    ImGui::SetItemTooltip(T("Отмечает все дома, подходящие под фильтр, и снимает остальные."));
    FlowSameLine(BtnW(T("Снять все"), true));
    if (ImGui::SmallButton(T("Снять все"))) { std::fill(g_houseSel.begin(), g_houseSel.end(), 0); g_autoHouse = false; g_dirty = true; }
    if (ImGui::RadioButton(T("иконки"), g_houseIcons)) g_houseIcons = true;
    FlowSameLine(CheckW(T("таблица"))); if (ImGui::RadioButton(T("таблица"), !g_houseIcons)) g_houseIcons = false;
    if (g_houseIcons) { HouseIconGrid(passes); return; }
    // scrolls sideways in a narrow panel instead of squeezing the name column to nothing (user screenshot 2026-11-29)
    const ImGuiTableFlags flags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
                                  ImGuiTableFlags_Sortable | ImGuiTableFlags_Resizable;
    int shareSum = 0;
    for (size_t i = 0; i < g_houseSel.size(); ++i) if (g_houseSel[i]) shareSum += std::max(0, g_houseShare[i]);
    if (ImGui::BeginTable("houses", 8, flags, ImVec2(0, ImGui::GetContentRegionAvail().y))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(T("Дом"), ImGuiTableColumnFlags_WidthFixed, 210);
        ImGui::TableSetupColumn(T("Доля"), ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort, 112);
        ImGui::TableSetupColumn(T("Жителей"), ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_DefaultSort | ImGuiTableColumnFlags_PreferSortDescending, 70);
        ImGui::TableSetupColumn(T("Размер, м"), ImGuiTableColumnFlags_WidthFixed, 80);
        ImGui::TableSetupColumn(T("Кач."), ImGuiTableColumnFlags_WidthFixed, 46);
        ImGui::TableSetupColumn(T("Материал"), ImGuiTableColumnFlags_WidthFixed, 78);
        ImGui::TableSetupColumn(T("Стиль"), ImGuiTableColumnFlags_WidthFixed, 96);
        ImGui::TableSetupColumn(T("м³ на жит."), ImGuiTableColumnFlags_WidthFixed, 74);
        ImGui::TableHeadersRow();
        ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs();
        if (g_houseOrder.empty() || (specs && specs->SpecsDirty)) { SortHouses(specs); if (specs) specs->SpecsDirty = false; }
        for (int i : g_houseOrder) {
            const BuildingType& b = all[i];
            if (g_onlySelected && !g_houseSel[i]) continue;
            if (!passes(b)) continue;
            if (g_filter[0] && b.name.find(g_filter) == std::string::npos && b.id.find(g_filter) == std::string::npos) continue;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::PushID(i);
            bool sel = g_houseSel[i] != 0;
            if (ImGui::Checkbox(b.name.c_str(), &sel)) ToggleHouse(i, sel);
            ImGui::SetItemTooltip("%s", b.id.c_str());
            ImGui::TableNextColumn();
            if (sel) {      // share of this type among the houses of the district
                ImGui::SetNextItemWidth(FitW(58));
                if (ImGui::DragInt("##share", &g_houseShare[i], 1.0f, 0, 100, "%d")) { g_houseShare[i] = std::clamp(g_houseShare[i], 0, 100); g_dirty = true; }
                ImGui::SetItemTooltip(T("Вес этого типа. Потяните мышью или дважды кликните и введите число.\nСправа — получившаяся доля среди домов района."));
                FlowSameLine(); ImGui::Text("%d %%", shareSum > 0 ? (int)lroundf(100.0f * g_houseShare[i] / shareSum) : 0);
            }
            ImGui::PopID();
            ImGui::TableNextColumn(); ImGui::Text("%d", b.capacity);
            ImGui::TableNextColumn(); ImGui::Text("%.0fx%.0f", b.sx, b.sz);
            ImGui::TableNextColumn(); if (b.quality > 0) ImGui::Text("%.2f", b.quality); else ImGui::TextDisabled("-");
            ImGui::TableNextColumn(); ImGui::TextUnformatted(MaterialName(b.material));
            ImGui::TableNextColumn(); ImGui::TextUnformatted(StyleName(b.style));
            ImGui::TableNextColumn(); ImGui::Text("%.0f", HouseVolume(b) / std::max(1, b.capacity));
            ImGui::SetItemTooltip(T("Объём здания на одного жителя — чем меньше, тем дешевле стройка на человека\n(игра считает стоимость по стенам и крыше модели)."));
        }
        ImGui::EndTable();
    }
}

void TabServices() {
    const auto& all = catalog::All();
    ImGui::TextDisabled(T("Что строить в квартале и на сколько жителей одно здание."));
    if (ImGui::BeginTable("services", 3, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn(T("Что строить"), ImGuiTableColumnFlags_WidthFixed, 170);
        ImGui::TableSetupColumn(T("Здание"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(T("1 на N жит."), ImGuiTableColumnFlags_WidthFixed, 100);
        ImGui::TableHeadersRow();
        for (auto& s : g_services) {
            ImGui::PushID((int)(&s - g_services.data()));
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::BeginDisabled(s.typeIndex < 0);
            if (ImGui::Checkbox(T(s.label), &s.enabled)) g_dirty = true;
            if (s.typeIndex >= 0) ImGui::SetItemTooltip("%s", all[s.typeIndex].id.c_str());
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::BeginCombo("##type", s.typeIndex >= 0 ? all[s.typeIndex].name.c_str() : T("нет в игре"))) {
                for (size_t i = 0; i < all.size(); ++i) {
                    if (all[i].category != s.category) continue;
                    char label[200]; snprintf(label, sizeof(label), T("%s  (%.0fx%.0f м)##%d"), all[i].name.c_str(), all[i].sx, all[i].sz, (int)i);
                    if (ImGui::Selectable(label, s.typeIndex == (int)i)) { s.typeIndex = (int)i; g_dirty = true; }
                }
                ImGui::EndCombo();
            }
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::InputInt("##per", &s.perResidents, 0)) { s.perResidents = std::clamp(s.perResidents, 100, 100000); g_dirty = true; }
            ImGui::EndDisabled();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

// A world point can be clicked through the game only if it is on screen, clear of the game HUD, and not hidden
// behind a hill (the game picks the first terrain point under the cursor).
bool Clickable(const V3& w) {
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    float sx, sy;
    V3 p{ w.x, eng::TerrainHeight(w.x, w.z), w.z };
    if (!eng::WorldToScreen(p, ds.x, ds.y, sx, sy)) return false;
    if (sx < 60 || sy < 70 || sx > ds.x - 60 || sy > ds.y - 190) return false;
    V3 hit;
    if (!eng::ScreenToTerrain(sx, sy, ds.x, ds.y, hit)) return false;
    return fabsf(hit.x - w.x) + fabsf(hit.z - w.z) < 5.0f;
}

// Lines of the plan (footpaths or the street) drawn with the game's own line tool: click at every point of a
// polyline, right click to end it. Long pieces are split so the line follows the ground.
struct LineJob { std::vector<V3> pos; std::vector<int> action, frames; int lines = 0, skipped = 0; };
void AddLine(LineJob& job, float u1, float v1, float u2, float v2) {
    float len = sqrtf((u2 - u1) * (u2 - u1) + (v2 - v1) * (v2 - v1));
    if (len < 3.0f) return;
    int n = std::max(1, (int)ceilf(len / 70.0f));
    std::vector<V3> pts;
    for (int i = 0; i <= n; ++i) {
        float t = (float)i / n;
        pts.push_back(LocalToWorld(g_area, u1 + (u2 - u1) * t, v1 + (v2 - v1) * t, 0));
        if (!Clickable(pts.back())) { ++job.skipped; return; }
    }
    auto step = [&](const V3& w, int action, int frames) { job.pos.push_back(w); job.action.push_back(action); job.frames.push_back(frames); };
    for (size_t i = 0; i + 1 < pts.size(); ++i) {     // press at the start, drag, release at the end
        const V3& a = pts[i]; const V3& b = pts[i + 1];
        V3 mid{ (a.x + b.x) / 2, 0, (a.z + b.z) / 2 };
        step(a, 0, 14); step(a, 3, 10); step(mid, 3, 10); step(b, 3, 16); step(b, 0, 8);
    }
    ++job.lines;
}
void LineButton(const char* what, const char* tool, LineJob& job) {
    char t[220];
    if (job.lines == 0) snprintf(t, sizeof(t), T("%s: нечего строить%s"), what, job.skipped ? T(" (всё за экраном или за холмом)") : "");
    else if (job.skipped) snprintf(t, sizeof(t), T("Проложить в игре %s — %d отрезков (не видно ещё %d)"), what, job.lines, job.skipped);
    else snprintf(t, sizeof(t), T("Проложить в игре %s — %d отрезков"), what, job.lines);
    ImGui::BeginDisabled(job.lines == 0 || eng::AutoBuildActive());
    if (ImGui::Button(t, ImVec2(-FLT_MIN, 0))) { ImVec2 ds = PixelSize(); eng::StartScript(job.pos, job.action, job.frames, ds.x, ds.y); }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip(T("Сначала выберите в игровом меню «Транспортная отрасль» %s.\nМод сам протянет каждый отрезок игровым инструментом: двигает настоящий курсор и зажимает кнопку.\nПанель на это время прячется, мышь не трогайте. Esc — остановить. Платит игра.\nОтрезок к зданию начинается точно в его точке подключения, чтобы игра к ней привязалась.\nПорядок: сначала улицы и подъезды, потом дорожки.\nОтрезки, концы которых за экраном, под панелями игры или закрыты холмом, пропускаются —\nподнимите камеру выше и смотрите на участок сверху. Камеру во время работы не двигайте."), tool);
}

// Everything of the plan placed at once by direct calls into the game (the mechanism behind the game's own
// "paste area"): streets, buildings, driveways, footpaths. Buildings the game refuses because the ground is
// uneven get their pad levelled and one more try.
struct InstantRun {
    int phase = 0;                      // 0 idle, 1 first batch, 2 levelling, 3 retry batch, 4 gap repair
    int repaired = 0;                   // gap repair rounds done (up to 3, each tries other links)
    std::vector<eng::InstantJob> jobs;
    std::vector<int> plan;              // per job: index of the plan building, -1 for lines
    std::vector<int> retry;             // plan buildings waiting for levelling
    std::vector<eng::InstantJob> lineRetry;     // utility lines that failed while some buildings were still missing
    std::vector<eng::InstantJob> built;         // road / footpath pieces the game accepted (checked in its network)
    int bOk = 0, bAll = 0, rOk = 0, rAll = 0, pOk = 0, pAll = 0, nOk = 0, nAll = 0, dOk = 0, dAll = 0;
    std::string note;
} g_inst;
bool g_sameChain = false;   // the next InstantLine continues the previous wire / pipe (a corner of one route)
void InstantLine(int kind, int lineType, float u1, float v1, float u2, float v2, float h1 = 0, float h2 = 0, bool curve = false) {
    float len = sqrtf((u2 - u1) * (u2 - u1) + (v2 - v1) * (v2 - v1));
    if (len < 0.5f) return;
    static int chainNo = 0; if (!g_sameChain) ++chainNo;
    int n = std::max(1, (int)ceilf(len / 60.0f));     // pieces of at most 60 m: the game refuses a long wire / pipe in one piece (straight start tangents keep the joints from bending)
    // every cut is a pole / joint: it must not stand on a building or a street (the game refuses that pole and the
    // rest of the line, in-game log v0.59). A cut that does is slid along the line to the nearest free spot.
    std::vector<float> ts(n + 1);
    for (int i = 0; i <= n; ++i) ts[i] = (float)i / n;
    if (kind == 3) for (int i = 1; i < n; ++i) {
        auto bad = [&](float t) {
            float u = u1 + (u2 - u1) * t, v = v1 + (v2 - v1) * t;
            for (auto& b : g_plan.buildings) if (fabsf(u - b.u) < b.w / 2 + 3 && fabsf(v - b.v) < b.d / 2 + 3) return true;
            for (auto& rd : g_plan.roads) {
                float du = rd.u2 - rd.u1, dv = rd.v2 - rd.v1, l2 = du * du + dv * dv;
                float k = l2 > 0 ? std::clamp(((u - rd.u1) * du + (v - rd.v1) * dv) / l2, 0.0f, 1.0f) : 0;
                if (hypotf(rd.u1 + du * k - u, rd.v1 + dv * k - v) < rd.width / 2 + 2) return true;
            }
            for (auto& rd : g_plan.drives) {
                float du = rd.u2 - rd.u1, dv = rd.v2 - rd.v1, l2 = du * du + dv * dv;
                float k = l2 > 0 ? std::clamp(((u - rd.u1) * du + (v - rd.v1) * dv) / l2, 0.0f, 1.0f) : 0;
                if (hypotf(rd.u1 + du * k - u, rd.v1 + dv * k - v) < 6) return true;
            }
            return false;
        };
        if (!bad(ts[i])) continue;
        float best = -1;
        for (float d = 1; d <= 25 && best < 0; d += 1)
            for (int sg = -1; sg <= 1; sg += 2) {
                float t = ts[i] + sg * d / len;
                if (t > ts[i - 1] + 10 / len && t < 1 - 10 / len && !bad(t)) { best = t; break; }
            }
        if (best >= 0) ts[i] = best;
        else Log("wire: no free spot for a pole near %.0f %.0f", u1 + (u2 - u1) * ts[i], v1 + (v2 - v1) * ts[i]);
    }
    for (int i = 0; i < n; ++i) {
        float t0 = ts[i], t1 = ts[i + 1];
        eng::InstantJob j; j.kind = kind; j.lineType = lineType;
        j.a = LocalToWorld(g_area, u1 + (u2 - u1) * t0, v1 + (v2 - v1) * t0, 0);
        j.b = LocalToWorld(g_area, u1 + (u2 - u1) * t1, v1 + (v2 - v1) * t1, 0);
        if (i == 0) j.ha = h1;
        if (i == n - 1) j.hb = h2;
        j.curve = curve;
        if (kind == 3) j.chain = chainNo;   // a utility line: once a piece is refused the rest would hang in the air
        g_inst.jobs.push_back(j); g_inst.plan.push_back(-1);
    }
}
// The game joins lines end to end only: a piece that stops on the middle of another one just lies on top of it.
// So every line is cut wherever another line of the set ends on it or crosses it, and all pieces share end points.
// Returns the pieces with the index of the line each came from.
std::vector<std::pair<PathSeg, int>> Noded(const std::vector<PathSeg>& in) {
    std::vector<std::pair<PathSeg, int>> out;
    for (size_t i = 0; i < in.size(); ++i) {
        const PathSeg& s = in[i];
        float du = s.u2 - s.u1, dv = s.v2 - s.v1, len2 = du * du + dv * dv, len = sqrtf(len2);
        if (len < 0.05f) continue;
        std::vector<float> cuts;
        auto onMe = [&](float u, float v) {          // a point of another line lying on this one, away from its ends
            float t = ((u - s.u1) * du + (v - s.v1) * dv) / len2;
            if (t * len < 0.5f || (1 - t) * len < 0.5f) return;
            float pu = s.u1 + du * t - u, pv = s.v1 + dv * t - v;
            if (pu * pu + pv * pv < 0.5f * 0.5f) cuts.push_back(t);
        };
        for (size_t j = 0; j < in.size(); ++j) {
            if (j == i) continue;
            const PathSeg& o = in[j];
            onMe(o.u1, o.v1); onMe(o.u2, o.v2);
            float eu = o.u2 - o.u1, ev = o.v2 - o.v1, den = du * ev - dv * eu;      // a real crossing
            if (fabsf(den) < 1e-4f) continue;
            float t = ((o.u1 - s.u1) * ev - (o.v1 - s.v1) * eu) / den, w = ((o.u1 - s.u1) * dv - (o.v1 - s.v1) * du) / den;
            if (w > 0 && w < 1 && t * len > 0.5f && (1 - t) * len > 0.5f) cuts.push_back(t);
        }
        std::sort(cuts.begin(), cuts.end());
        float prev = 0;
        for (size_t k = 0; k <= cuts.size(); ++k) {
            float t = k < cuts.size() ? cuts[k] : 1.0f;
            if (k < cuts.size() && (t - prev) * len < 0.5f) continue;          // two neighbours ending on almost the same spot share one cut
            out.push_back({ PathSeg{ s.u1 + du * prev, s.v1 + dv * prev, s.u1 + du * t, s.v1 + dv * t }, (int)i });
            prev = t;
        }
    }
    return out;
}
eng::InstantJob InstantBuilding(const Placed& b) {
    eng::InstantJob j; j.kind = 0; j.type = catalog::All()[b.type].id;
    j.a = LocalToWorld(g_area, b.ou, b.ov, 0);
    j.rot = g_buildRotSign * (atan2f(g_area.uz, g_area.ux) + b.rot * kPi / 2 + b.tilt); j.mirror = b.mirror;
    j.shift = !b.stop;
    return j;
}
std::vector<eng::InstantJob> g_crossPending;     // footpath crossings waiting for their streets to be finished (CrossTick)
int   g_crossDone = 0;
// Experiment (flag file DistrictPlanner.jointest, after a selftest has set the area): one road along u through the
// middle of the area, then footpaths at right angles from 16 m away ending at different distances from the road axis.
// The log tells which were built and whether the road network changed (= a joint / crossing was made).
void JoinTest(int part) {     // part 1: only the road, 2: only the footpaths, 0: both
    g_inst = InstantRun();
    float cu = (g_area.minU + g_area.maxU) / 2, cv = (g_area.minV + g_area.maxV) / 2;
    int rk = g_roadKind; { FILE* f = _wfopen((GameDir() + L"DistrictPlanner.roadkind").c_str(), L"r"); if (f) { fscanf(f, "%d", &rk); fclose(f); } }
    Log("jointest: road kind %d", rk);
    if (part != 2) {   // road pieces end exactly where the footpaths will cross it (a node at each crossing)
        float xs[8] = { cu - 60, cu - 50, cu - 30, cu - 10, cu + 10, cu + 30, cu + 50, cu + 60 };
        for (int k = 0; k + 1 < 8; ++k) InstantLine(1, rk, xs[k], cv, xs[k + 1], cv);
    }
    const float ends[6] = { 6.0f, 5.0f, 4.2f, 3.0f, 0.0f, -8.0f };
    for (int k = 0; k < 6 && part != 1; ++k) {
        float u = cu - 50 + k * 20;
        InstantLine(2, g_pathKind - 1, u, cv + 16, u, cv + ends[k]);
        Log("jointest: footpath %d ends %.1f m from the road axis", k, ends[k]);
    }
    g_inst.phase = 1;
    eng::QueueInstant(g_inst.jobs);
}

bool g_sketch = false;    // the Sketch tab: build only the streets and the stops
void InstantStart() {
    g_inst = InstantRun();
    g_gapPts.clear(); g_gapTried.clear();
    std::vector<PathSeg> rd;        // streets and driveways cut at each other's ends, so they join
    for (auto& s : g_plan.roads) rd.push_back({ s.u1, s.v1, s.u2, s.v2 });
    const int nStreets = (int)rd.size();
    // a driveway shorter than 10 m is refused by the game, and the street cut where it would join then lost its piece
    // too (in-game selftest 3). Such driveways are left out; the road check after the build (RoadRepair) asks the game
    // for a driveway to those buildings instead.
    if (!g_sketch) for (auto& d : g_plan.drives) if (hypotf(d.u2 - d.u1, d.v2 - d.v1) >= 10.0f) rd.push_back(d);
    else Log("driveway %.0f %.0f - %.0f %.0f (%.1f m) left to the road check", d.u1, d.v1, d.u2, d.v2, hypotf(d.u2 - d.u1, d.v2 - d.v1));
    const auto roadPieces = Noded(rd);
    // Order (user, 2026-11-28): the arteries first (the main street, the ring and the cross street, with the stops that
    // stand on them - their road connections are the joints of the artery), then the other buildings, then the other
    // streets and the driveways joined to the arteries, the footpaths and crossings, the road check of every building,
    // and last the utility lines that are ticked.
    auto addBuildings = [&](bool stops) {
        for (size_t i = 0; i < g_plan.buildings.size(); ++i) {
            const Placed& b = g_plan.buildings[i];
            if (b.stop != stops) continue;
            V3 w = LocalToWorld(g_area, b.u, b.v, 0);
            if (eng::Occupied(w.x, w.z) & 1) continue;      // already there
            g_inst.jobs.push_back(InstantBuilding(b)); g_inst.plan.push_back((int)i);
            if (b.stop) { V3 w2 = LocalToWorld(g_area, b.ou, b.ov, 0); Log("stop building at world %.0f %.0f", w2.x, w2.z); }
        }
    };
    // Order (user, 2026-11-30, as the game is built by hand): stops, all streets and arcs, the buildings (moved off a
    // road the game refuses them for), driveways, footpaths (trunk, then every entrance), road checks. A/B flags:
    // DistrictPlanner.oldorder = buildings first, DistrictPlanner.midorder = v0.131 (arteries, buildings, other streets).
    const bool oldOrder = GetFileAttributesW((GameDir() + L"DistrictPlanner.oldorder").c_str()) != INVALID_FILE_ATTRIBUTES;
    const bool midOrder = !oldOrder && GetFileAttributesW((GameDir() + L"DistrictPlanner.midorder").c_str()) != INVALID_FILE_ATTRIBUTES;
    addBuildings(true);
    if (oldOrder) addBuildings(false);
    // arteries: the main street (at the main street's line), arcs of the ring, and the widest streets when widths differ
    std::vector<char> roadMain(g_plan.roads.size(), 0);
    {   float wMax = 0, wMin = 1e9f;
        for (auto& r : g_plan.roads) { wMax = std::max(wMax, r.width); wMin = std::min(wMin, r.width); }
        for (size_t k = 0; k < g_plan.roads.size(); ++k) {
            const RoadSeg& r = g_plan.roads[k];
            bool mainLine = fabsf(r.v1 - g_roadV) < 0.5f && fabsf(r.v2 - g_roadV) < 0.5f;
            roadMain[k] = mainLine || (wMax - wMin > 0.5f && r.width >= wMax - 0.1f);
        }
        // an arc continues the piece before it (it takes its direction from it): same pass, right after it
        for (size_t k = 1; k < g_plan.roads.size(); ++k) if (g_plan.roads[k].curve) roadMain[k] = roadMain[k - 1];
    }
    // a street is cut where it crosses a trail / footpath of the game, so each crossing becomes a joint of two pieces
    // (whole pieces across trails were refused, v0.38.0 test)
    // Streets go in pieces cut at every point where another street or a driveway joins or crosses them: a street or
    // driveway ending in the middle of a built street (no node there) was refused on flat, clear ground (v0.46.0 log:
    // whole cross streets and most 13 m driveways). Pieces shorter than 10 m are merged into the next (the game refuses them).
    std::vector<PathSeg> streetPieces; std::vector<char> pieceCurve, pieceMain;
    for (int k = 0; k < nStreets; ++k) {
        size_t before = streetPieces.size();
        if (k < (int)g_plan.roads.size() && g_plan.roads[k].curve) { streetPieces.push_back(rd[k]); pieceCurve.push_back(1); pieceMain.push_back(roadMain[k]); continue; }   // an arc: whole
        std::vector<PathSeg> mine;
        for (auto& pc : roadPieces) if (pc.second == k) mine.push_back(pc.first);
        if (mine.empty()) continue;
        // a short stub at either end (past the last junction) is dropped, not merged: merging it removed the node
        // where another street joins, and that street was refused
        auto plen = [](const PathSeg& p) { return hypotf(p.u2 - p.u1, p.v2 - p.v1); };
        if (mine.size() > 1 && plen(mine.front()) < 10) mine.erase(mine.begin());
        if (mine.size() > 1 && plen(mine.back()) < 10) mine.pop_back();
        PathSeg cur = mine[0];
        for (size_t q = 1; q < mine.size(); ++q) {
            float lc = plen(cur);
            if (lc < 10) { cur.u2 = mine[q].u2; cur.v2 = mine[q].v2; continue; }
            streetPieces.push_back(cur); pieceCurve.push_back(0); cur = mine[q];
        }
        streetPieces.push_back(cur); pieceCurve.push_back(0);
        while (pieceMain.size() < streetPieces.size()) pieceMain.push_back(k < (int)roadMain.size() && roadMain[k]);
        (void)before;
    }
    if (GetFileAttributesW((GameDir() + L"DistrictPlanner.wholestreets").c_str()) != INVALID_FILE_ATTRIBUTES) {   // A/B switch: old behaviour
        streetPieces.clear(); pieceCurve.clear(); pieceMain.clear();
        for (int k = 0; k < nStreets; ++k) { streetPieces.push_back(rd[k]); pieceCurve.push_back(0); pieceMain.push_back(k < (int)roadMain.size() && roadMain[k]); }
    }
    // L-corners: a node where exactly two street pieces meet at an angle (no driveway, no third street) is a kink, and the
    // game refuses a kink at a two-piece node (village selftest 2026-11-28: all 10 refused street pieces ended at such a
    // corner). Both pieces are shortened by up to 12 m and an arc of the game joins them - it leaves the first piece along
    // its direction and, the corner being symmetric, arrives along the second.
    struct Corner { V2 a, b; char main; char drive = 0; };
    std::vector<Corner> corners;
    // the driveways go through the same corner check (an L-shaped driveway was refused the same way)
    std::vector<PathSeg> drivePieces;
    for (auto& pc : roadPieces) if (pc.second >= nStreets) drivePieces.push_back(pc.first);
    {
        const size_t nS = streetPieces.size();
        std::vector<PathSeg*> all; std::vector<char> curv, mainF;
        for (size_t k = 0; k < nS; ++k) { all.push_back(&streetPieces[k]); curv.push_back(pieceCurve[k]); mainF.push_back(pieceMain[k]); }
        for (auto& d : drivePieces) { all.push_back(&d); curv.push_back(0); mainF.push_back(0); }
        std::vector<char> dead(all.size(), 0);
        auto plen = [](const PathSeg& p) { return hypotf(p.u2 - p.u1, p.v2 - p.v1); };
        auto at = [](const PathSeg& p, int e) { return e ? V2{ p.u2, p.v2 } : V2{ p.u1, p.v1 }; };
        auto crossesBuilding = [&](V2 a, V2 b) {
            for (auto& bl : g_plan.buildings) for (int q = 1; q < 10; ++q) {
                float u = a.u + (b.u - a.u) * q / 10, v = a.v + (b.v - a.v) * q / 10;
                if (fabsf(u - bl.u) < bl.w / 2 + 2 && fabsf(v - bl.v) < bl.d / 2 + 2) return true;
            }
            return false;
        };
        int arcs = 0, chords = 0;
        for (size_t i = 0; i < all.size(); ++i) for (int ei = 0; ei < 2; ++ei) {
            if (curv[i] || dead[i]) continue;
            V2 n = at(*all[i], ei);
            int cnt = 0; size_t j = 0; int ej = 0;
            for (size_t k = 0; k < all.size(); ++k) if (!dead[k]) for (int e = 0; e < 2; ++e)
                if (hypotf(at(*all[k], e).u - n.u, at(*all[k], e).v - n.v) < 0.5f) { ++cnt; if (k != i) { j = k; ej = e; } }
            if (cnt != 2 || j <= i || curv[j]) continue;
            // a street piece and a driveway are never merged or rounded together: the short-L chord turned a ring piece
            // into a slanted "driveway" to a substation, built first, and the next ring piece bent into it (2026-11-29)
            if ((i >= nS) != (j >= nS)) continue;
            bool stop = false; for (auto& sp : g_plan.stops) if (hypotf(sp.u - n.u, sp.v - n.v) < 20) stop = true;   // a stop's road connection
            if (stop) continue;
            V2 fi = at(*all[i], 1 - ei), fj = at(*all[j], 1 - ej);
            float li = plen(*all[i]), lj = plen(*all[j]);
            if (li < 0.5f || lj < 0.5f) continue;
            V2 di{ (fi.u - n.u) / li, (fi.v - n.v) / li }, dj{ (fj.u - n.u) / lj, (fj.v - n.v) / lj };
            if (di.u * dj.u + di.v * dj.v < -0.9f) continue;        // nearly straight: no corner
            float r = std::min({ 12.0f, li - 10, lj - 10 });
            // a driveway bend: one straight piece from the street to the building when it passes clear of the buildings
            // (in-game 2026-11-28: both legs and the arc of an L driveway refused, a dead-end stub stayed at the house)
            const bool driveL = i >= nS && j >= nS;   // both legs are driveway pieces
            if (driveL && hypotf(fj.u - fi.u, fj.v - fi.v) >= 10 && !crossesBuilding(fi, fj)) {
                *all[i] = { fi.u, fi.v, fj.u, fj.v }; dead[j] = 1; ++chords;
                continue;
            }
            if (r >= 8) {
                V2 pi{ n.u + di.u * r, n.v + di.v * r }, pj{ n.u + dj.u * r, n.v + dj.v * r };
                PathSeg& A = *all[i]; PathSeg& B = *all[j];
                if (ei) { A.u2 = pi.u; A.v2 = pi.v; } else { A.u1 = pi.u; A.v1 = pi.v; }
                if (ej) { B.u2 = pj.u; B.v2 = pj.v; } else { B.u1 = pj.u; B.v1 = pj.v; }
                corners.push_back({ pi, pj, (char)(mainF[i] || mainF[j]), (char)(i >= nS || j >= nS) });
                ++arcs;
            } else if (hypotf(fj.u - fi.u, fj.v - fi.v) >= 10 && !crossesBuilding(fi, fj)) {
                *all[i] = { fi.u, fi.v, fj.u, fj.v }; dead[j] = 1;    // a short L: one straight piece instead
                ++chords;
            }
        }
        // the dead ones are taken out (streets keep their flags in step)
        std::vector<PathSeg> sp2; std::vector<char> pc2, pm2;
        for (size_t k = 0; k < nS; ++k) if (!dead[k]) { sp2.push_back(streetPieces[k]); pc2.push_back(pieceCurve[k]); pm2.push_back(pieceMain[k]); }
        std::vector<PathSeg> dp2;
        for (size_t k = 0; k < drivePieces.size(); ++k) if (!dead[nS + k]) dp2.push_back(drivePieces[k]);
        streetPieces.swap(sp2); pieceCurve.swap(pc2); pieceMain.swap(pm2); drivePieces.swap(dp2);
        if (arcs || chords) Log("instant build: %d corners rounded with arcs, %d short L-bends replaced by one straight piece", arcs, chords);
    }
    int nMain = 0; for (char c : pieceMain) nMain += c;
    Log(oldOrder ? "instant build order (old): %d stops, buildings, %d artery pieces, %d buildings, %d other street pieces, driveways, footpaths, road checks"
        : midOrder ? "instant build order (v0.131): %d stops, %d artery pieces, then %d buildings, %d other street pieces, driveways, footpaths, road checks"
        : "instant build order: %d stops, %d artery pieces and the other streets, then %d buildings (%d of the street pieces off the arteries), driveways, footpaths, road checks",
        (int)std::count_if(g_plan.buildings.begin(), g_plan.buildings.end(), [](const Placed& b) { return b.stop; }), nMain,
        (int)std::count_if(g_plan.buildings.begin(), g_plan.buildings.end(), [](const Placed& b) { return !b.stop; }), (int)streetPieces.size() - nMain);
    // A straight road piece takes its direction at the start from the piece already standing there: started at a node
    // where only a cross street ends, it came out as an arc bulging outward (in-game 2026-11-28: the ring road bent into
    // a half circle where the main street met it - the user's "loop"). So a straight piece starts at a free end or at
    // one where a standing piece runs on in line; when both ends are bad it is built from its middle outward.
    std::vector<PathSeg> emitted;
    auto badStart = [&](float u, float v, float du, float dv) {
        bool any = false, inLine = false; float l = std::max(0.01f, hypotf(du, dv));
        for (auto& e : emitted) for (int k = 0; k < 2; ++k) {
            float eu = k ? e.u2 : e.u1, ev = k ? e.v2 : e.v1;
            if (hypotf(eu - u, ev - v) > 0.6f) continue;
            any = true;
            float edu = e.u2 - e.u1, edv = e.v2 - e.v1, el = std::max(0.01f, hypotf(edu, edv));
            if (fabsf((edu * du + edv * dv) / (el * l)) > 0.95f) inLine = true;
        }
        return any && !inLine;
    };
    auto straightRoad = [&](float u1, float v1, float u2, float v2) {
        float du = u2 - u1, dv = v2 - v1, len = hypotf(du, dv);
        bool s1 = badStart(u1, v1, du, dv), s2 = badStart(u2, v2, -du, -dv);
        if (s1 && !s2) { std::swap(u1, u2); std::swap(v1, v2); }
        else if (s1 && s2 && len >= 20) {
            float mu = (u1 + u2) / 2, mv = (v1 + v2) / 2;
            Log("road piece %.0f %.0f - %.0f %.0f: both ends join cross streets - built from its middle", u1, v1, u2, v2);
            InstantLine(1, g_roadKind, mu, mv, u1, v1); InstantLine(1, g_roadKind, mu, mv, u2, v2);
            emitted.push_back({ u1, v1, u2, v2 });
            return;
        }
        InstantLine(1, g_roadKind, u1, v1, u2, v2);
        emitted.push_back({ u1, v1, u2, v2 });
    };
    // At a T the street that runs through is built before the one that ends on it: a ring piece that arrived at the
    // loose end of the main street was taken by the game as that street's continuation and bent into a half circle
    // (in-game 2026-11-28: 25 m bulge on a 54 m piece, both sides of the ring - the user's "loop"). level = how many
    // stems stand in front of a piece; pieces are built by level within each pass.
    std::vector<int> level(streetPieces.size(), 0);
    {
        auto ends = [&](size_t k, int e) { const PathSeg& q = streetPieces[k]; return e ? V2{ q.u2, q.v2 } : V2{ q.u1, q.v1 }; };
        auto dir = [&](size_t k) { const PathSeg& q = streetPieces[k]; float l = std::max(0.01f, hypotf(q.u2 - q.u1, q.v2 - q.v1)); return V2{ (q.u2 - q.u1) / l, (q.v2 - q.v1) / l }; };
        struct T { size_t stem, a, b; };
        std::vector<T> ts;
        for (size_t i = 0; i < streetPieces.size(); ++i) for (int e = 0; e < 2; ++e) {
            V2 n = ends(i, e); std::vector<size_t> at;
            for (size_t k = 0; k < streetPieces.size(); ++k) for (int f = 0; f < 2; ++f) if (hypotf(ends(k, f).u - n.u, ends(k, f).v - n.v) < 0.6f) at.push_back(k);
            if (at.size() != 3 || at[0] != i) continue;      // each T once (from its first piece)
            for (size_t x = 0; x < 3; ++x) {
                size_t a = at[(x + 1) % 3], b = at[(x + 2) % 3];
                V2 da = dir(a), db = dir(b), dx = dir(at[x]);
                if (fabsf(da.u * db.u + da.v * db.v) > 0.95f && fabsf(dx.u * da.u + dx.v * da.v) < 0.5f) ts.push_back({ at[x], a, b });
            }
        }
        // an artery piece that ends on a street of the later pass waits for that pass (the main street is an artery, the
        // ring is not: its end at the ring came first and bent the ring; pulling the ring forward instead put it in
        // front of the houses beside it - 5 of them refused, code 1)
        for (int it = 0; it < 4; ++it) for (auto& t : ts) if (pieceMain[t.stem] && !(pieceMain[t.a] && pieceMain[t.b])) pieceMain[t.stem] = 0;
        for (int it = 0; it < 8; ++it) for (auto& t : ts) level[t.stem] = std::max(level[t.stem], std::max(level[t.a], level[t.b]) + 1);
        if (!ts.empty()) Log("instant build: %d T junctions - the street that ends there goes after the one running through", (int)ts.size());
    }
    int maxLevel = 0; for (int l : level) maxLevel = std::max(maxLevel, l);
    for (int pass = 0; pass < 2; ++pass) {
    if (pass == 1 && midOrder) addBuildings(false);      // v0.131: the buildings came after the arteries
    for (int lv = 0; lv <= maxLevel; ++lv)
    for (size_t k = 0; k < streetPieces.size(); ++k) {
        if (level[k] != lv) continue;
        if ((pieceMain[k] != 0) != (pass == 0)) continue;
        const PathSeg& sg = streetPieces[k];
        float du = sg.u2 - sg.u1, dv = sg.v2 - sg.v1, len = sqrtf(du * du + dv * dv);
        std::vector<float> ts{ 0.0f, 1.0f };
        if (g_cutAtTrails) for (auto& L : g_extPaths) for (size_t q = 0; q + 1 < L.size(); ++q) {
            const V2 &c = L[q], &d = L[q + 1];
            float r2u = d.u - c.u, r2v = d.v - c.v, den = du * r2v - dv * r2u;
            if (fabsf(den) < 1e-6f) continue;
            float t = ((c.u - sg.u1) * r2v - (c.v - sg.v1) * r2u) / den, w = ((c.u - sg.u1) * dv - (c.v - sg.v1) * du) / den;
            if (t > 0 && t < 1 && w >= 0 && w <= 1) ts.push_back(t);
        }
        std::sort(ts.begin(), ts.end());
        std::vector<float> cut{ 0.0f };          // drop cuts closer than 12 m to the previous one (the game refuses short roads)
        for (size_t q = 1; q + 1 < ts.size(); ++q) if ((ts[q] - cut.back()) * len >= 12 && (1 - ts[q]) * len >= 12) cut.push_back(ts[q]);
        cut.push_back(1.0f);
        if (pieceCurve[k]) { InstantLine(1, g_roadKind, sg.u1, sg.v1, sg.u2, sg.v2, 0, 0, true); emitted.push_back(sg); continue; }
        for (size_t q = 0; q + 1 < cut.size(); ++q)
            straightRoad(sg.u1 + du * cut[q], sg.v1 + dv * cut[q], sg.u1 + du * cut[q + 1], sg.v1 + dv * cut[q + 1]);
    }
    for (auto& c : corners) if (!c.drive && (c.main != 0) == (pass == 0)) { InstantLine(1, g_roadKind, c.a.u, c.a.v, c.b.u, c.b.v, 0, 0, true); emitted.push_back({ c.a.u, c.a.v, c.b.u, c.b.v }); }   // the arcs, once both pieces stand
    }
    if (!oldOrder && !midOrder) addBuildings(false);   // every street stands: now the buildings
    // driveways are drawn from the street: a road piece that starts on a built road joins it, one that ends on it was
    // refused (v0.91 joins, in-game 2026-11-28: a driveway ending on the ring road refused)
    for (auto d : drivePieces) {
        auto onStreet = [&](float u, float v) {
            for (auto& sp : streetPieces) if (hypotf(sp.u1 - u, sp.v1 - v) < 0.6f || hypotf(sp.u2 - u, sp.v2 - v) < 0.6f) return true;
            return false;
        };
        (void)onStreet;
        straightRoad(d.u1, d.v1, d.u2, d.v2);     // from the building end: started on the street it bent into an arc
    }
    for (auto& c : corners) if (c.drive) InstantLine(1, g_roadKind, c.a.u, c.a.v, c.b.u, c.b.v, 0, 0, true);
    // footpaths: the lines that run along a street at the pavement distance are the street's own pavements when the
    // street has them; the rest is built
    auto alongStreet = [&](const PathSeg& p) {
        if (g_roadKind != 2) return false;
        // only a line really along the street: both horizontal or both vertical, beside the street's own stretch
        // (was: any slanted entrance link counted as "vertical" and 9 of them were never built - in-game 2026-11-29)
        for (auto& rd : g_plan.roads) {
            bool horiz = fabsf(rd.v1 - rd.v2) < 0.01f, vert = fabsf(rd.u1 - rd.u2) < 0.01f;
            bool phoriz = fabsf(p.v1 - p.v2) < 0.01f, pvert = fabsf(p.u1 - p.u2) < 0.01f;
            if (!((horiz && phoriz) || (vert && pvert))) continue;
            float off = horiz ? fabsf(p.v1 - rd.v1) : fabsf(p.u1 - rd.u1);
            float a0 = horiz ? std::min(rd.u1, rd.u2) : std::min(rd.v1, rd.v2), a1 = horiz ? std::max(rd.u1, rd.u2) : std::max(rd.v1, rd.v2);
            float pm = horiz ? (p.u1 + p.u2) / 2 : (p.v1 + p.v2) / 2;
            if (off > rd.width / 2 + 0.5f && off < rd.width / 2 + 3.5f && pm > a0 - 1 && pm < a1 + 1) return true;
        }
        return false;
    };
    // trunk first (row footpaths and the links between rows and to the street), then the links to the entrances,
    // so every entrance joins a line that already stands
    {
        // only lines that are really built cut each other: the walking lines along a street are not built, and cutting
        // the entrance links where they cross them left 2-3 m pieces the game refuses (v0.42.0 test: 122 of 178 refusals)
        std::vector<PathSeg> built; std::vector<int> srcOf;
        for (size_t k = 0; k < g_plan.paths.size(); ++k)
            if (k >= g_plan.pathBuild.size() || g_plan.pathBuild[k]) { built.push_back(g_plan.paths[k]); srcOf.push_back((int)k); }
        auto pieces = Noded(built);
        for (auto& pc : pieces) pc.second = srcOf[pc.second];
        {   // debug: every planned link must come out of the noding in one piece at least
            std::vector<char> seen(g_plan.paths.size(), 0);
            for (auto& pc : pieces) seen[pc.second] = 1;
            for (size_t k = 0; k < srcOf.size(); ++k) if (!seen[srcOf[k]]) { const PathSeg& p = g_plan.paths[srcOf[k]]; V3 a = LocalToWorld(g_area, p.u1, p.v1, 0), b = LocalToWorld(g_area, p.u2, p.v2, 0); Log("footpath %.1f %.1f -> %.1f %.1f lost in noding", a.x, a.z, b.x, b.z); }
        }
        std::vector<eng::InstantJob> kerbJobs;   // pieces along the far kerb of a paired crossing: queued after the crossings
        auto isLink = [&](int src) {
            const auto& p = g_plan.paths[src];
            for (auto& q : g_plan.pedPts) if (fabsf(q.u - p.u1) + fabsf(q.v - p.v1) < 0.5f || fabsf(q.u - p.u2) + fabsf(q.v - p.v2) < 0.5f) return true;
            return false;
        };
        for (int pass = 0; pass < 2; ++pass)
            for (auto& pc : pieces) {
                if (pc.second < (int)g_plan.pathBuild.size() && !g_plan.pathBuild[pc.second]) continue;
                if (pass == 1 && isLink(pc.second) && alongStreet(pc.first)) { V3 a = LocalToWorld(g_area, pc.first.u1, pc.first.v1, 0); Log("entrance footpath at %.1f %.1f skipped as a pavement line", a.x, a.z); }
                if (alongStreet(pc.first) || isLink(pc.second) != (pass == 1)) continue;
                {   // a piece crossing a street of the plan waits until that street is finished (see CrossTick)
                    const PathSeg& q = pc.first; bool crosses = false;
                    for (auto& rd : g_plan.roads) {
                        float r1u = q.u2 - q.u1, r1v = q.v2 - q.v1, r2u = rd.u2 - rd.u1, r2v = rd.v2 - rd.v1, den = r1u * r2v - r1v * r2u;
                        if (fabsf(den) < 1e-6f) continue;
                        float t = ((rd.u1 - q.u1) * r2v - (rd.v1 - q.v1) * r2u) / den, w = ((rd.u1 - q.u1) * r1v - (rd.v1 - q.v1) * r1u) / den;
                        if (t > 0.02f && t < 0.98f && w >= 0 && w <= 1) { crosses = true; break; }
                    }
                    // a link that ends on a street's axis (v0.96): built once the street stands, like a crossing
                    for (auto& rd : g_plan.roads) {
                        if (crosses) break;
                        float du = rd.u2 - rd.u1, dv = rd.v2 - rd.v1, l2 = du * du + dv * dv;
                        if (l2 < 1) continue;
                        for (int e = 0; e < 2 && !crosses; ++e) {
                            float eu = e ? q.u2 : q.u1, ev = e ? q.v2 : q.v1;
                            float t = ((eu - rd.u1) * du + (ev - rd.v1) * dv) / l2;
                            if (t > 0.01f && t < 0.99f && hypotf(rd.u1 + du * t - eu, rd.v1 + dv * t - ev) < 0.5f) crosses = true;
                        }
                    }
                    if (crosses) {
                        eng::InstantJob j; j.kind = 2; j.lineType = g_pathKind - 1;
                        j.a = LocalToWorld(g_area, q.u1, q.v1, 0); j.b = LocalToWorld(g_area, q.u2, q.v2, 0);
                        g_crossPending.push_back(j);
                        Log("queued to wait for the street: footpath %.1f %.1f -> %.1f %.1f", j.a.x, j.a.z, j.b.x, j.b.z);
                        continue;
                    }
                }
                if (pc.second < (int)g_plan.pathBuild.size() && g_plan.pathBuild[pc.second] == 2) {   // after its crossing
                    eng::InstantJob j; j.kind = 2; j.lineType = g_pathKind - 1;
                    j.a = LocalToWorld(g_area, pc.first.u1, pc.first.v1, 0); j.b = LocalToWorld(g_area, pc.first.u2, pc.first.v2, 0);
                    kerbJobs.push_back(j);
                    continue;
                }
                if (pass == 1) { V3 a = LocalToWorld(g_area, pc.first.u1, pc.first.v1, 0), b = LocalToWorld(g_area, pc.first.u2, pc.first.v2, 0); Log("entrance footpath queued now %.1f %.1f -> %.1f %.1f", a.x, a.z, b.x, b.z); }
                InstantLine(2, g_pathKind - 1, pc.first.u1, pc.first.v1, pc.first.u2, pc.first.v2);
            }
        if (!g_sketch) g_crossPending.insert(g_crossPending.end(), kerbJobs.begin(), kerbJobs.end());
    }
    // every building that needs a road: check its road exit in the game and find a driveway the game accepts if the
    // planned one did not join (after streets, driveways and footpaths, before the power lines and their poles)
    {   const auto& all = catalog::All();
        for (auto& b : g_plan.buildings) {
            if (b.stop || b.type < 0 || !all[b.type].needsRoad) continue;
            eng::InstantJob j; j.kind = 5; j.a = LocalToWorld(g_area, b.ou, b.ov, 0); j.lineType = g_roadKind;
            g_inst.jobs.push_back(j); g_inst.plan.push_back(-1);
        }
    }
    const UtilSeg* prevSeg = nullptr;
    for (auto& s : g_plan.utilLines) {      // after the buildings, so the ends snap to their connections
        if (!g_utilBuild[std::min(s.net, 3)]) continue;   // only the ticked networks (user, 2026-11-28); net 4 (high voltage) goes with power
        // manager offset, type, sub-type, start argument - as logged from the game's own tools
        const int pw = g_powerUnder ? 20 : 10;
        // net 4: high voltage (feed of the district's own transformer)
        const int net[5][4] = { { 0xfaf0, 20, 0, -20 }, { 0xfaf0, 20, 5, -20 }, { 0xfa98, 10, 0, -20 }, { 0xfa20, pw, 0, pw }, { 0xfa18, 10, 0, 10 } };
        size_t from = g_inst.jobs.size();
        g_sameChain = prevSeg && prevSeg->net == s.net && fabsf(prevSeg->u2 - s.u1) + fabsf(prevSeg->v2 - s.v1) < 0.1f;
        prevSeg = &s;
        InstantLine(3, net[s.net][1], s.u1, s.v1, s.u2, s.v2, s.h1, s.h2);
        g_sameChain = false;
        for (size_t k = from; k < g_inst.jobs.size(); ++k) { g_inst.jobs[k].mgr = net[s.net][0]; g_inst.jobs[k].sub = net[s.net][2]; g_inst.jobs[k].arg = net[s.net][3]; }
    }
    if (g_inst.jobs.empty()) { g_inst.note = T("Нечего строить."); return; }
    if (g_sketch) {     // sketch: only the streets and the stops / bus stations (user, 2026-11-30: "empty blocks, only a
                        // draft - the player places the rest himself"); no buildings, driveways, footpaths or networks
        std::vector<eng::InstantJob> keep; std::vector<int> keepPlan;
        for (size_t i = 0; i < g_inst.jobs.size(); ++i) {
            const eng::InstantJob& j = g_inst.jobs[i]; int pi = i < g_inst.plan.size() ? g_inst.plan[i] : -1;
            bool stop = j.kind == 0 && pi >= 0 && pi < (int)g_plan.buildings.size() && g_plan.buildings[pi].stop;
            if (stop || j.kind == 1) { keep.push_back(j); keepPlan.push_back(pi); }
        }
        Log("sketch build: %d of %d jobs (streets and stops only)", (int)keep.size(), (int)g_inst.jobs.size());
        g_inst.jobs.swap(keep); g_inst.plan.swap(keepPlan);
    }
    eng::QueueInstant(g_inst.jobs);
    g_inst.phase = 1;
}
// After a build: which entrances really reach the street over what the game accepted. The net = built streets,
// driveways and footpaths (plus the street edges people walk on); pieces touch when an end lies on another piece.
// Entrances outside the street's net are gaps: logged and marked on the map.
void CheckGaps(const InstantRun& r) {
    g_gapPts.clear(); g_gapFix.clear();
    struct S { V3 a, b; bool road; };
    std::vector<S> segs;
    for (auto& j : r.built) segs.push_back({ j.a, j.b, j.kind == 1 });
    // crossings still waiting for their street to be finished count as links (the game joins them once the street
    // stands, CrossTick); without this every house behind one was a "gap" and the repair drew pieces onto the axis of
    // an unfinished street, which the game always refuses (in-game test 2026-11-18: 3 rounds, 0 built)
    for (auto& j : g_crossPending) segs.push_back({ j.a, j.b, true });
    // a stop is a pass-through piece of the street that people walk through
    for (auto& b : g_plan.buildings) if (b.stop) {
        V3 w = LocalToWorld(g_area, b.ou, b.ov, 0);
        if (!(eng::Occupied(w.x, w.z) & 1)) continue;
        segs.push_back({ LocalToWorld(g_area, b.ou - b.w / 2 - 1, b.ov, 0), LocalToWorld(g_area, b.ou + b.w / 2 + 1, b.ov, 0), true });
        segs.push_back({ LocalToWorld(g_area, b.ou, b.ov - b.d / 2 - 1, 0), LocalToWorld(g_area, b.ou, b.ov + b.d / 2 + 1, 0), true });
        for (int sd = -1; sd <= 1; sd += 2)    // its edges, where footpaths end
            segs.push_back({ LocalToWorld(g_area, b.u - b.w / 2 - 1, b.v + sd * (b.d / 2 + 1), 0), LocalToWorld(g_area, b.u + b.w / 2 + 1, b.v + sd * (b.d / 2 + 1), 0), true });
    }
    if (segs.empty()) return;
    auto onSeg = [](const S& s, float x, float z, float tol) {
        float dx = s.b.x - s.a.x, dz = s.b.z - s.a.z, l2 = dx * dx + dz * dz;
        float t = l2 > 1e-6f ? std::clamp(((x - s.a.x) * dx + (z - s.a.z) * dz) / l2, 0.0f, 1.0f) : 0.0f;
        return hypotf(s.a.x + dx * t - x, s.a.z + dz * t - z) < tol;
    };
    std::vector<int> par(segs.size());
    for (size_t k = 0; k < par.size(); ++k) par[k] = (int)k;
    std::function<int(int)> root = [&](int x) { return par[x] == x ? x : par[x] = root(par[x]); };
    for (size_t a = 0; a < segs.size(); ++a)
        for (size_t b = a + 1; b < segs.size(); ++b) {
            bool joined;
            if (segs[a].road || segs[b].road) {         // a footpath joins a street only when drawn onto it
                const float tol = 4.0f;
                joined = onSeg(segs[b], segs[a].a.x, segs[a].a.z, tol) || onSeg(segs[b], segs[a].b.x, segs[a].b.z, tol) ||
                         onSeg(segs[a], segs[b].a.x, segs[b].a.z, tol) || onSeg(segs[a], segs[b].b.x, segs[b].b.z, tol);
                // a crossing (zebra) runs across the street: its ends lie ~6 m off the axis, but the pieces cross
                if (!joined) {
                    const V3 &p = segs[a].a, &q = segs[a].b, &r2 = segs[b].a, &t = segs[b].b;
                    auto cr = [](float ax, float az, float bx, float bz, float cx, float cz) { return (bx - ax) * (cz - az) - (bz - az) * (cx - ax); };
                    float d1 = cr(p.x, p.z, q.x, q.z, r2.x, r2.z), d2 = cr(p.x, p.z, q.x, q.z, t.x, t.z);
                    float d3 = cr(r2.x, r2.z, t.x, t.z, p.x, p.z), d4 = cr(r2.x, r2.z, t.x, t.z, q.x, q.z);
                    joined = ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0)) && d1 != 0 && d2 != 0 && d3 != 0 && d4 != 0;
                }
            } else {                                    // footpaths join end to end only (the game's own rule)
                auto closeTo = [](const V3& p, const V3& q) { return hypotf(p.x - q.x, p.z - q.z) < 1.5f; };
                joined = closeTo(segs[a].a, segs[b].a) || closeTo(segs[a].a, segs[b].b) || closeTo(segs[a].b, segs[b].a) || closeTo(segs[a].b, segs[b].b);
            }
            if (joined) par[root((int)a)] = root((int)b);
        }
    // the street's net = the component with the most street pieces (taking the first street piece picked a lone stub
    // whenever one came first, and then every entrance of the district was reported as a gap - selftest 2026-11-28)
    int mainRoot = -1;
    {   std::vector<int> roadCnt(segs.size(), 0); int nets = 0;
        for (size_t k = 0; k < segs.size(); ++k) if (segs[k].road && roadCnt[root((int)k)]++ == 0) ++nets;
        for (size_t k = 0; k < segs.size(); ++k) if (roadCnt[k] && (mainRoot < 0 || roadCnt[k] > roadCnt[mainRoot])) mainRoot = (int)k;
        if (nets > 1) Log("gap check: %d separate street nets, the largest has %d pieces", nets, mainRoot >= 0 ? roadCnt[mainRoot] : 0);
    }
    if (mainRoot < 0) {
        std::vector<int> cnt(segs.size(), 0); for (size_t k = 0; k < segs.size(); ++k) ++cnt[root((int)k)];
        for (size_t k = 0; k < segs.size(); ++k) if (mainRoot < 0 || cnt[root((int)k)] > cnt[mainRoot]) mainRoot = root((int)k);
    }
    const auto& all = catalog::All();
    int checked = 0, checkedMir = 0;
    for (auto& b : g_plan.buildings) {
        if (b.stop) continue;
        if (!(eng::Occupied(LocalToWorld(g_area, b.u, b.v, 0).x, LocalToWorld(g_area, b.u, b.v, 0).z) & 1)) continue;   // the building is not there
        // a building is joined when any of its entrances is (the link goes to the cheapest one)
        bool has = false, ok = false; V3 first{};
        for (auto& c : all[b.type].conns) {
            if (c.kind != 0) continue;
            float cs[4][2] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } };     // quarter turns, as the planner turns models
            V2 pt = PlacedTurn(b, c.x, c.z); float cu = pt.u, cv = pt.v;
            V3 w = LocalToWorld(g_area, b.ou + cu, b.ov + cv, 0);
            if (!has) first = w;
            has = true;
            for (size_t k = 0; k < segs.size() && !ok; ++k) if (root((int)k) == mainRoot && onSeg(segs[k], w.x, w.z, 3.0f)) ok = true;
        }
        if (!has) continue;
        ++checked; if (b.mirror) ++checkedMir;
        if (!ok) {
            g_gapPts.push_back(first);
            // why: the nearest built piece, whether it belongs to the street's net, how far its ends are from a street
            float best = 1e9f; int bk = -1;
            for (size_t k = 0; k < segs.size(); ++k) for (float d = 0.5f; d < 60; d += 0.5f) if (onSeg(segs[k], first.x, first.z, d)) { if (d < best) { best = d; bk = (int)k; } break; }
            float endRoad = 1e9f;
            if (bk >= 0) for (size_t k = 0; k < segs.size(); ++k) if (segs[k].road) for (float d = 0.5f; d < 40; d += 0.5f)
                if (onSeg(segs[k], segs[bk].a.x, segs[bk].a.z, d) || onSeg(segs[k], segs[bk].b.x, segs[bk].b.z, d)) { endRoad = std::min(endRoad, d); break; }
            Log("gap: no entrance of '%s' at %.1f %.1f is joined to the street; nearest piece %.1f m (%s, in street net %d), its ends %.1f m from a street centre line%s",
                all[b.type].id.c_str(), first.x, first.z, best, bk < 0 ? "-" : segs[bk].road ? "street" : "footpath", bk >= 0 && root(bk) == mainRoot, endRoad, b.mirror ? " (mirrored)" : "");
            diag::Count("gap.nearest_piece_in_net", bk >= 0 && root(bk) == mainRoot);
        }
    }
    Log("gap check: %d entrances checked (%d mirrored), %d not joined, %d built pieces", checked, checkedMir, (int)g_gapPts.size(), (int)segs.size());
    {   // debug: how the built net falls apart
        std::map<int, int> sz, roads;
        for (size_t k = 0; k < segs.size(); ++k) { ++sz[root((int)k)]; if (segs[k].road) ++roads[root((int)k)]; }
        std::string t;
        for (auto& kv : sz) { char b[48]; snprintf(b, sizeof(b), " [%d pieces, %d road%s]", kv.second, roads[kv.first], kv.first == mainRoot ? ", main" : ""); t += b; }
        Log("gap check: parts of the net:%s", t.c_str());
        for (size_t k = 0; k < segs.size() && k < 400; ++k) if (segs[k].road) Log("gap check: road piece %.1f %.1f -> %.1f %.1f part %d", segs[k].a.x, segs[k].a.z, segs[k].b.x, segs[k].b.z, root((int)k));
    }
    // Repair plan: one footpath per cut-off piece of net (or per lone entrance), from its point nearest to the
    // street's net, straight, not through a building of the plan. Targets: the street net's footpaths and the edge of
    // its carriageway (a footpath meeting a street joins its pavement).
    auto blocked = [&](V3 p, V3 q) {
        float len = hypotf(q.x - p.x, q.z - p.z);
        for (float t = 2.5f; t < len - 1.0f; t += 1.0f) {
            V3 m{ p.x + (q.x - p.x) * t / len, 0, p.z + (q.z - p.z) * t / len };
            V2 l = WorldToLocal(g_area, m);
            for (auto& bb : g_plan.buildings) if (fabsf(l.u - bb.u) < bb.w / 2 + 3.0f && fabsf(l.v - bb.v) < bb.d / 2 + 6.0f) return true;   // the zone with its apron: the game cuts a path there
            if (t < len - 7) for (auto& rd : g_plan.roads) {       // never along / on a street (in-game: 100 m repair pieces on the pavement line, all refused)
                float du = rd.u2 - rd.u1, dv = rd.v2 - rd.v1, l2 = du * du + dv * dv;
                float k = l2 > 0 ? std::clamp(((l.u - rd.u1) * du + (l.v - rd.v1) * dv) / l2, 0.0f, 1.0f) : 0;
                if (hypotf(rd.u1 + du * k - l.u, rd.v1 + dv * k - l.v) < rd.width / 2 + 2.5f) return true;
            }
        }
        return false;
    };
    std::vector<V3> targets;
    for (size_t k = 0; k < segs.size(); ++k) {
        if (root((int)k) != mainRoot) continue;
        const S& sg = segs[k];
        if (!sg.road) { targets.push_back({ sg.a.x, 0, sg.a.z }); targets.push_back({ sg.b.x, 0, sg.b.z }); continue; }   // footpaths join at piece ends only
        if (!g_crossPending.empty()) continue;   // streets still under construction: a piece onto one is refused
        float len = hypotf(sg.b.x - sg.a.x, sg.b.z - sg.a.z);
        for (float t = 0; t <= len + 0.01f; t += 4.0f) {
            V3 p{ sg.a.x + (sg.b.x - sg.a.x) * std::min(t, len) / std::max(len, 0.01f), 0, sg.a.z + (sg.b.z - sg.a.z) * std::min(t, len) / std::max(len, 0.01f) };
            if (!sg.road) { targets.push_back(p); continue; }
            if (t < 12 || t > len - 12) continue;   // street pieces end at junctions: no footpath into a road junction
            float nx = -(sg.b.z - sg.a.z) / std::max(len, 0.01f), nz = (sg.b.x - sg.a.x) / std::max(len, 0.01f), off = 0.0f;   // onto the street itself: only that joins
            targets.push_back({ p.x + nx * off, 0, p.z + nz * off });
            targets.push_back({ p.x - nx * off, 0, p.z - nz * off });
        }
    }
    std::vector<int> done;
    for (auto& w : g_gapPts) {
        int comp = -1;
        for (size_t k = 0; k < segs.size(); ++k) if (onSeg(segs[k], w.x, w.z, 3.0f)) { comp = root((int)k); break; }
        if (comp >= 0 && std::find(done.begin(), done.end(), comp) != done.end()) continue;
        std::vector<V3> src;
        if (comp < 0) src.push_back(w);
        else {
            done.push_back(comp);
            for (size_t k = 0; k < segs.size(); ++k) {
                if (root((int)k) != comp) continue;
                const S& sg = segs[k]; float len = hypotf(sg.b.x - sg.a.x, sg.b.z - sg.a.z);
                for (float t = 0; t <= len + 0.01f; t += 4.0f) src.push_back({ sg.a.x + (sg.b.x - sg.a.x) * std::min(t, len) / std::max(len, 0.01f), 0, sg.a.z + (sg.b.z - sg.a.z) * std::min(t, len) / std::max(len, 0.01f) });
            }
        }
        float bd = 1e9f; V3 bs{}, bt{};
        for (auto& p : src) for (auto& q : targets) {
            float d = hypotf(q.x - p.x, q.z - p.z);
            if (d < 5.5f || d >= bd || d > 120) continue;          // the game refuses footpaths under ~5 m
            bool tried = false;
            for (auto& tr : g_gapTried) if (hypotf(tr.first.x - p.x, tr.first.z - p.z) + hypotf(tr.second.x - q.x, tr.second.z - q.z) < 8) { tried = true; break; }
            if (tried || blocked(p, q)) continue;
            bd = d; bs = p; bt = q;
        }
        if (bd < 1e8f) g_gapFix.push_back({ bs, bt });
        else Log("gap repair: no free straight way for the piece at %.1f %.1f", w.x, w.z);
    }
}
// Crossings of entrance footpaths over the plan's streets. The game joins a footpath to a road only where it crosses a
// finished road (a crossing over an old road joined it; over a road still under construction - road piece list +0x260
// not empty - every attempt was refused, v0.43.0). So these pieces wait and are tried again every 30 s until the
// roads are built; each success is a crossing that links the houses to the street.
bool  g_crossRunning = false;
DWORD g_crossLast = 0;
extern int g_indRun, g_parkRun;      // industry / park builds own the instant queue while they run (industry.inl, parks.inl)
void CrossTick() {
    if (!g_crossRunning && (g_indRun || g_parkRun)) return;
    if (g_crossRunning) {
        if (eng::InstantBusy()) return;
        g_crossRunning = false;
        std::vector<int> codes; eng::InstantResults(codes);
        std::vector<eng::InstantJob> left;
        for (size_t i = 0; i < g_crossPending.size(); ++i) { if (i < codes.size() && codes[i] == 1) { ++g_crossDone; Log("crossing joined at %.0f %.0f -> %.0f %.0f", g_crossPending[i].a.x, g_crossPending[i].a.z, g_crossPending[i].b.x, g_crossPending[i].b.z); } else left.push_back(g_crossPending[i]); }
        if (left.size() != g_crossPending.size()) Log("crossings: %d joined, %d still waiting for their roads", (int)(g_crossPending.size() - left.size()), (int)left.size());
        g_crossPending.swap(left);
        return;
    }
    static int tries = 0;
    if (g_crossPending.empty()) { tries = 0; return; }
    if (g_inst.phase != 0 || eng::InstantBusy() || GetTickCount() - g_crossLast < 30000) return;
    g_crossLast = GetTickCount();
    if (++tries > 10) {                 // the roads are long finished: the game will not take these (it kept refusing every 30 s)
        Log("crossings: %d refused 10 times - given up", (int)g_crossPending.size());
        diag::Count("build.crossing_given_up", false);
        g_crossPending.clear(); tries = 0; return;
    }
    eng::QueueInstant(g_crossPending);
    g_crossRunning = true;
}

void InstantTick() {
    InstantRun& r = g_inst;
    if (r.phase == 0 || eng::InstantBusy()) return;
    if (r.phase == 2) {                 // pads levelled: try those buildings again
        if (eng::LevelPending()) return;
        r.jobs.clear(); r.plan.clear();
        for (int bi : r.retry) { r.jobs.push_back(InstantBuilding(g_plan.buildings[bi])); r.plan.push_back(bi); }
        for (auto& j : r.lineRetry) { r.jobs.push_back(j); r.plan.push_back(-1); }
        r.lineRetry.clear();
        r.retry.clear();
        eng::QueueInstant(r.jobs);
        r.phase = 3;
        return;
    }
    std::vector<int> codes; eng::InstantResults(codes);
    std::vector<eng::InstantJob> failedLines, steepStreets;
    for (size_t i = 0; i < r.jobs.size() && i < codes.size(); ++i) {
        const eng::InstantJob& j = r.jobs[i];
        if (j.kind == 0) {
            if (r.phase == 1) ++r.bAll;
            if (codes[i] == -1) ++r.bOk;
            else if (codes[i] == 1 && r.plan[i] >= 0) {     // "building on a road": whose road is it?
                const Placed& b = g_plan.buildings[r.plan[i]];
                auto dRect = [&](float u, float v) { float du = std::max(0.0f, fabsf(u - b.u) - b.w / 2), dv = std::max(0.0f, fabsf(v - b.v) - b.d / 2); return sqrtf(du * du + dv * dv); };
                auto dSeg = [&](float u1, float v1, float u2, float v2) {
                    float best = 1e9f;
                    for (int k = 0; k <= 20; ++k) { float t = k / 20.0f; best = std::min(best, dRect(u1 + (u2 - u1) * t, v1 + (v2 - v1) * t)); }
                    return best;
                };
                float game = 1e9f, plan = 1e9f, drive = 1e9f;
                for (auto& L : g_extRoadsL) for (size_t k = 0; k + 1 < L.size(); ++k) game = std::min(game, dSeg(L[k].u, L[k].v, L[k + 1].u, L[k + 1].v));
                for (auto& s : g_plan.roads) plan = std::min(plan, dSeg(s.u1, s.v1, s.u2, s.v2) - s.width / 2);
                for (auto& s : g_plan.drives) drive = std::min(drive, dSeg(s.u1, s.v1, s.u2, s.v2));
                Log("road clash '%s': game road centre %.1f m from the footprint, plan street edge %.1f m, driveway %.1f m",
                    catalog::All()[b.type].id.c_str(), game, plan, drive);
            }
            else if (r.phase == 1 && codes[i] == 10) r.retry.push_back(r.plan[i]);
        } else if (j.kind == 1) {
            ++r.rAll;
            if (codes[i] == 1) { ++r.rOk; r.built.push_back(j); }
            else {      // refused street: what does it cross?
                V2 a1 = WorldToLocal(g_area, j.a), b1 = WorldToLocal(g_area, j.b);
                auto cross = [&](const std::vector<std::vector<V2>>& set, float& minAng, float& minEnd) {
                    int n = 0;
                    for (auto& L : set) for (size_t k = 0; k + 1 < L.size(); ++k) {
                        const V2 &c = L[k], &d = L[k + 1];
                        float r1u = b1.u - a1.u, r1v = b1.v - a1.v, r2u = d.u - c.u, r2v = d.v - c.v;
                        float den = r1u * r2v - r1v * r2u;
                        if (fabsf(den) < 1e-6f) continue;
                        float t = ((c.u - a1.u) * r2v - (c.v - a1.v) * r2u) / den, q = ((c.u - a1.u) * r1v - (c.v - a1.v) * r1u) / den;
                        if (t < 0 || t > 1 || q < 0 || q > 1) continue;
                        ++n;
                        float l1 = sqrtf(r1u * r1u + r1v * r1v), l2 = sqrtf(r2u * r2u + r2v * r2v);
                        minAng = std::min(minAng, acosf(std::min(1.0f, fabsf(r1u * r2u + r1v * r2v) / (l1 * l2))) * 57.3f);
                        minEnd = std::min(minEnd, std::min(t, 1 - t) * l1);
                    }
                    return n;
                };
                float aP = 99, eP = 1e9f, aR = 99, eR = 1e9f;
                int nP = cross(g_extPaths, aP, eP), nR = cross(g_extRoadsL, aR, eR);
                float grade = 0, side = 0;     // steepest 5 m step along the piece and across it
                float len = sqrtf((j.b.x - j.a.x) * (j.b.x - j.a.x) + (j.b.z - j.a.z) * (j.b.z - j.a.z));
                float tx = (j.b.x - j.a.x) / std::max(1.0f, len), tz = (j.b.z - j.a.z) / std::max(1.0f, len);
                for (float d = 0; d + 5 <= len; d += 5) {
                    float x = j.a.x + tx * d, z = j.a.z + tz * d;
                    grade = std::max(grade, fabsf(eng::TerrainHeight(x + tx * 5, z + tz * 5) - eng::TerrainHeight(x, z)) / 5);
                    side = std::max(side, fabsf(eng::TerrainHeight(x - tz * 5, z + tx * 5) - eng::TerrainHeight(x + tz * 5, z - tx * 5)) / 10);
                }
                if (grade > 0.12f && r.phase == 1) steepStreets.push_back(j);   // the ground gets evened along it, then a retry
                // tried again later with the footpath crossings (every 30 s, 10 times): a cross street piece refused during
                // the build was taken by the game afterwards (probe 2026-11-29) - left as a dead-end stub before. Both
                // halves too: the build's own variants may have put up one half already.
                if (!j.curve && r.phase == 1) {
                    eng::InstantJob h1 = j, h2 = j; V3 m{ (j.a.x + j.b.x) / 2, 0, (j.a.z + j.b.z) / 2 };
                    h1.b = m; h2.a = m;
                    g_crossPending.push_back(j); g_crossPending.push_back(h1); g_crossPending.push_back(h2);
                }
                Log("street refused %.0f %.0f -> %.0f %.0f (%.0f m): crosses %d trails (min angle %.0f, nearest to an end %.1f m), %d game roads (angle %.0f, %.1f m), grade %.0f %%, cross slope %.0f %%",
                    j.a.x, j.a.z, j.b.x, j.b.z, len, nP, aP, eP, nR, aR, eR, grade * 100, side * 100);
            }
            if (codes[i] == 1) {
                float len = sqrtf((j.b.x - j.a.x) * (j.b.x - j.a.x) + (j.b.z - j.a.z) * (j.b.z - j.a.z)), grade = 0;
                for (float d = 0; d + 5 <= len; d += 5) {
                    float x = j.a.x + (j.b.x - j.a.x) * d / len, z = j.a.z + (j.b.z - j.a.z) * d / len;
                    grade = std::max(grade, fabsf(eng::TerrainHeight(x + (j.b.x - j.a.x) * 5 / len, z + (j.b.z - j.a.z) * 5 / len) - eng::TerrainHeight(x, z)) / 5);
                }
                Log("street built (%.0f m), grade %.0f %%", len, grade * 100);
            }
        }
        else if (j.kind == 3) { if (r.phase == 1) ++r.nAll; if (codes[i] == 1) ++r.nOk; else if (r.phase == 1) failedLines.push_back(j); }
        else if (j.kind == 5) { if (r.phase == 1) { ++r.dAll; if (codes[i] == 1) ++r.dOk; } }
        else { if (r.phase != 4) ++r.pAll; if (codes[i] == 1) { ++r.pOk; r.built.push_back(j); } }   // repair attempts are not planned pieces: not counted in the total
    }
    if (r.phase == 1 && (!r.retry.empty() || !steepStreets.empty())) {
        r.lineRetry = failedLines;
        r.lineRetry.insert(r.lineRetry.end(), steepStreets.begin(), steepStreets.end());
        std::vector<V3> pts;
        // steep street pieces: a corridor 2 m wider than the street on each side is set to an even slope from end
        // to end (free levelling, the same as under the buildings)
        for (auto& j : steepStreets) {
            float len = sqrtf((j.b.x - j.a.x) * (j.b.x - j.a.x) + (j.b.z - j.a.z) * (j.b.z - j.a.z));
            if (len < 1) continue;
            float tx = (j.b.x - j.a.x) / len, tz = (j.b.z - j.a.z) / len, ha = eng::TerrainHeight(j.a.x, j.a.z), hb = eng::TerrainHeight(j.b.x, j.b.z);
            float half = (g_roadType == 2 ? 9.0f : 4.0f) + 2.0f;
            for (float d = -2; d <= len + 2.01f; d += 2.5f)
                for (float o = -half; o <= half + 0.01f; o += 2.5f) {
                    float t = std::clamp(d / len, 0.0f, 1.0f);
                    pts.push_back({ j.a.x + tx * d - tz * o, ha + (hb - ha) * t, j.a.z + tz * d + tx * o });
                }
        }
        if (!steepStreets.empty()) Log("levelling under %d steep street pieces, %d points", (int)steepStreets.size(), (int)pts.size());
        for (int bi : r.retry) {
            const Placed& b = g_plan.buildings[bi];
            for (float du = -b.w / 2 - 4; du <= b.w / 2 + 4.01f; du += 2.5f)
                for (float dv = -b.d / 2 - 4; dv <= b.d / 2 + 4.01f; dv += 2.5f) {
                    V3 w = LocalToWorld(g_area, b.u + du, b.v + dv, 0);
                    pts.push_back({ w.x, b.pad, w.z });
                }
        }
        eng::QueueLevel(pts);
        r.phase = 2;
        return;
    }
    if (!g_sketch) CheckGaps(r); else g_gapFix.clear();     // a sketch has no entrances to join
    if (r.repaired < 3 && !g_gapFix.empty()) {
        // repair: every entrance left out gets one straight footpath to the nearest point of the net that stands,
        // then the check runs again
        ++r.repaired;
        for (auto& fx : g_gapFix) g_gapTried.push_back(fx);
        r.jobs.clear(); r.plan.clear();
        for (auto& fx : g_gapFix) {
            eng::InstantJob j; j.kind = 2; j.lineType = g_pathKind - 1; j.a = fx.first; j.b = fx.second;
            r.jobs.push_back(j); r.plan.push_back(-1);
            Log("gap repair: footpath %.1f %.1f -> %.1f %.1f", j.a.x, j.a.z, j.b.x, j.b.z);
        }
        eng::QueueInstant(r.jobs);
        r.phase = 4;
        return;
    }
    char t[260];
    snprintf(t, sizeof(t), T("Построено (проверено по сети игры): зданий %d из %d, дорог %d из %d отрезков, дорожек %d из %d отрезков, сетей %d из %d отрезков."), r.bOk, r.bAll, r.rOk, r.rAll, r.pOk, r.pAll, r.nOk, r.nAll);
    r.note = t;
    g_planBuilt = true;
    r.note += T(" План закреплён: новый план — кнопкой «Пересобрать план».");
    if (!g_gapPts.empty()) { char g[160]; snprintf(g, sizeof(g), T(" Разрывы: %d вход(ов) не связаны с улицей — отмечены красным."), (int)g_gapPts.size()); r.note += g; }
    r.phase = 0;
    diag::Count("build.summary.buildings_all_ok", r.bOk == r.bAll); diag::Count("build.summary.roads_all_ok", r.rOk == r.rAll);
    diag::Count("build.summary.paths_all_ok", r.pOk == r.pAll); diag::Count("build.summary.utils_all_ok", r.nOk == r.nAll);
    if (!g_gapPts.empty()) diag::Fail("build.summary.gaps", "%d entrances not joined", (int)g_gapPts.size());
    diag::DumpNow("instant build finished");
    Log("instant build summary: buildings %d/%d, roads %d/%d, footpaths %d/%d, utility lines %d/%d, buildings joined to a road %d/%d", r.bOk, r.bAll, r.rOk, r.rAll, r.pOk, r.pAll, r.nOk, r.nAll, r.dOk, r.dAll);
}
// A flat pad under the district (user 2026-12-11: "level the district like a flat platform first, then build, smoothing
// the ground at its edges - or build over the relief, a checkbox"): the plane that best fits the ground inside the
// outline (slope at most 2 %), every heightmap texel inside set onto it, outside it eases back to the ground over about
// twice the height difference; texels under buildings and within 8 m of standing roads / paths / rails stay.
int g_padMode = 0;                  // 0 build over the relief, 1 a levelled pad first
static int g_padState = 0; static DWORD g_padT = 0; static bool g_padSawBusy = false;
static std::vector<V3> g_padPts;   // the levelled texels and their targets (the check after levelling)
static int PadLevel() {
    const Area& a = g_area; float ox = 0, oz = 0, step = 0;
    if (!a.ok || a.pts.size() < 3 || !eng::TerrainGrid(ox, oz, step)) return 0;
    auto inside = [&](float x, float z) { bool in = false;
        for (size_t i = 0, j = a.pts.size() - 1; i < a.pts.size(); j = i++) {
            const V3 &p = a.pts[i], &q = a.pts[j];
            if ((p.z > z) != (q.z > z) && x < (q.x - p.x) * (z - p.z) / (q.z - p.z) + p.x) in = !in; }
        return in; };
    auto edgeDist = [&](float x, float z) { float d = 1e9f;
        for (size_t i = 0, j = a.pts.size() - 1; i < a.pts.size(); j = i++) {
            const V3 &p = a.pts[j], &q = a.pts[i]; const float ex = q.x - p.x, ez = q.z - p.z, l2 = std::max(1e-4f, ex * ex + ez * ez);
            const float t = std::clamp(((x - p.x) * ex + (z - p.z) * ez) / l2, 0.0f, 1.0f);
            d = std::min(d, hypotf(x - p.x - ex * t, z - p.z - ez * t)); }
        return d; };
    float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
    for (auto& p : a.pts) { x0 = std::min(x0, p.x); x1 = std::max(x1, p.x); z0 = std::min(z0, p.z); z1 = std::max(z1, p.z); }
    const float cx = (x0 + x1) / 2, cz = (z0 + z1) / 2;
    // least squares plane h = k0 + k1 (x - cx) + k2 (z - cz) over the texels inside
    double S[3][4] = {};
    for (int ix = (int)ceilf((x0 - ox) / step); ix <= (int)floorf((x1 - ox) / step); ++ix)
        for (int iz = (int)ceilf((z0 - oz) / step); iz <= (int)floorf((z1 - oz) / step); ++iz) {
            const float x = ox + ix * step, z = oz + iz * step; if (!inside(x, z)) continue;
            const double r[3] = { 1, x - cx, z - cz }, h = eng::TerrainHeight(x, z);
            for (int i = 0; i < 3; ++i) { for (int j = 0; j < 3; ++j) S[i][j] += r[i] * r[j]; S[i][3] += r[i] * h; } }
    if (S[0][0] < 3) return 0;
    for (int c = 0; c < 3; ++c) { int pv = c; for (int r = c + 1; r < 3; ++r) if (fabs(S[r][c]) > fabs(S[pv][c])) pv = r;
        for (int k = 0; k < 4; ++k) std::swap(S[c][k], S[pv][k]);
        if (fabs(S[c][c]) < 1e-9) return 0;
        for (int r = 0; r < 3; ++r) if (r != c) { const double f = S[r][c] / S[c][c]; for (int k = 0; k < 4; ++k) S[r][k] -= f * S[c][k]; } }
    float k0 = (float)(S[0][3] / S[0][0]), k1 = (float)(S[1][3] / S[1][1]), k2 = (float)(S[2][3] / S[2][2]);
    const float g = hypotf(k1, k2); if (g > 0.02f) { k1 *= 0.02f / g; k2 *= 0.02f / g; }
    std::vector<V3> other;
    for (int mo : { 0xf7a0, 0xf968, 0xf908 }) { std::vector<std::vector<V3>> L; eng::ListNetLines(mo, L);
        for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) { const int n = std::max(1, (int)(hypotf(l[k + 1].x - l[k].x, l[k + 1].z - l[k].z) / 4));
            for (int q = 0; q <= n; ++q) other.push_back({ l[k].x + (l[k + 1].x - l[k].x) * q / n, 0, l[k].z + (l[k + 1].z - l[k].z) * q / n }); } }
    auto nearLine = [&](float x, float z) { for (auto& p : other) if (fabsf(p.x - x) < 8 && fabsf(p.z - z) < 8) return true; return false; };
    std::vector<V3> pts; float fill = 0, cut = 0; const float M = 60;
    for (int ix = (int)ceilf((x0 - M - ox) / step); ix <= (int)floorf((x1 + M - ox) / step); ++ix)
        for (int iz = (int)ceilf((z0 - M - oz) / step); iz <= (int)floorf((z1 + M - oz) / step); ++iz) {
            const float x = ox + ix * step, z = oz + iz * step, g0 = eng::TerrainHeight(x, z), t = k0 + k1 * (x - cx) + k2 * (z - cz);
            if (eng::Occupied(x, z) || nearLine(x, z)) continue;
            float y = t;
            if (!inside(x, z)) {
                if (g0 < 1) continue;                                           // the water beside stays
                const float w = std::clamp(2 * fabsf(t - g0) + 10, 15.0f, M), d = edgeDist(x, z);
                if (d >= w) continue;
                float f = 1 - d / w; f = f * f * (3 - 2 * f); y = g0 + (t - g0) * f;
            }
            if (fabsf(y - g0) < 0.05f) continue;
            fill = std::max(fill, y - g0); cut = std::max(cut, g0 - y);
            pts.push_back({ x, y, z });
        }
    Log("district pad: plane %.1f m, slope %.1f %%, %d texels (fill up to %.1f m, cut up to %.1f m)", k0, hypotf(k1, k2) * 100, (int)pts.size(), fill, cut);
    if (!pts.empty()) eng::QueueLevel(pts, true);
    g_padPts = pts;
    return (int)pts.size();
}
// runs every frame (panel open or not): pad levelled -> plan made again -> build
static void PadTick() {
    if (g_padState == 1 && !eng::LevelPending()) {
        float worst = 0, sum = 0; int off = 0;
        for (auto& p : g_padPts) { const float e = fabsf(eng::TerrainHeight(p.x, p.z) - p.y); worst = std::max(worst, e); sum += e; off += e > 0.3f; }
        Log("district pad check: %d texels, off the target up to %.2f m (mean %.2f, %d over 0.3 m)", (int)g_padPts.size(), worst, g_padPts.empty() ? 0.0f : sum / g_padPts.size(), off);
        g_dirty = g_areaChanged = true; g_padState = 2; g_padSawBusy = false; g_padT = GetTickCount(); }
    else if (g_padState == 2) { if (g_planBusy) g_padSawBusy = true;
        if ((g_padSawBusy && !g_planBusy && !g_dirty) || (!g_planBusy && !g_dirty && GetTickCount() - g_padT > 3000)) { g_padState = 0; Log("district pad: levelled, plan made again - building"); InstantStart(); } }
}
void InstantUi() {
    InstantTick();
    CrossTick();
    InstantRun& r = g_inst;
    if (r.phase) {
        ImGui::BeginDisabled();
        ImGui::Button(r.phase == 2 ? T("Выравниваю площадки под отклонённые здания…") : T("Строю…"), ImVec2(-FLT_MIN, 0));
        ImGui::EndDisabled();
        return;
    }
    {   // one switch for all networks; the Сети tab has each one, its node buildings and their radii
        bool anyU = g_utilBuild[0] || g_utilBuild[1] || g_utilBuild[2] || g_utilBuild[3];
        if (ImGui::Checkbox(T("строить коммуникации (вода, канализация, отопление, электричество)"), &anyU)) {
            for (int k = 0; k < 4; ++k) g_utilBuild[k] = g_utilShow[k] = anyU;
            g_dirty = true;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(T("Узлы: водораспределитель, канализационная станция, тепловой пункт, подстанция;\nпо отдельности и с радиусами — во вкладке «Сети». Уже стоящие узлы рядом учитываются."));
    }
    char t[160]; snprintf(t, sizeof(t), T("Построить всё сразу — %d зданий, улицы, подъезды, дорожки"), (int)g_plan.buildings.size());
    if (g_sketch) snprintf(t, sizeof(t), T("Построить набросок — только улицы и %d остановок"), (int)std::count_if(g_plan.buildings.begin(), g_plan.buildings.end(), [](const Placed& b) { return b.stop; }));
    if (g_planBusy) {       // countdown (user, 2026-11-29: "add a countdown - not clear whether it is doing anything"); the planner stops its rounds by ~1 min
        float el = (GetTickCount() - g_planT0) / 1000.0f, left = 60.0f - el;
        if (left > 0) ImGui::TextColored(ImVec4(0.65f, 0.35f, 0.05f, 1), T("Считаю план… осталось ~%.0f с (прошло %.0f с, игра не замирает)"), left, el);
        else ImGui::TextColored(ImVec4(0.65f, 0.35f, 0.05f, 1), T("Считаю план… заканчиваю (прошло %.0f с)"), el);
        ImGui::ProgressBar(std::min(1.0f, el / 60.0f), ImVec2(-1, 0), "");
    }
    {
        ImGui::TextUnformatted(T("рельеф:")); ImGui::SameLine();
        ImGui::RadioButton(T("строить поверх"), &g_padMode, 0); ImGui::SameLine();
        ImGui::RadioButton(T("ровная площадка под район"), &g_padMode, 1);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", T("Перед стройкой земля внутри контура выравнивается в ровную площадку (уклон не больше 2 %, подобран по рельефу, чтобы меньше копать), края плавно сходят к рельефу; потом план пересчитывается и строится. Выравнивание бесплатное и необратимое — сохранитесь заранее."));
    }
    if (g_padState) {   // the pad is being levelled, then the plan is made again on it, then the build starts (PadTick)
        ImGui::BeginDisabled();
        char lb[120]; snprintf(lb, sizeof(lb), g_padState == 1 ? T("Выравниваю площадку… осталось точек: %d") : T("Пересчитываю план на ровной площадке…"), eng::LevelPending());
        ImGui::Button(lb, ImVec2(-FLT_MIN, 0)); ImGui::EndDisabled();
        return;
    }
    ImGui::BeginDisabled(g_planBusy || (g_plan.buildings.empty() && g_plan.paths.empty()));
    if (ImGui::Button(t, ImVec2(-FLT_MIN, 0))) { if (g_padMode == 1 && PadLevel() > 0) g_padState = 1; else InstantStart(); }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip(T("Весь план ставится в игру одним действием, тем же способом, каким игра вставляет скопированную зону:\nничего выбирать в меню стройки и кликать не нужно, камера может стоять как угодно.\nПорядок: улицы, здания, подъезды, дорожки. Игра сама проверяет каждое место и берёт плату\nв текущем режиме стройки. Где земля слишком неровная, мод выравнивает площадку и повторяет."));
    if (!r.note.empty()) ImGui::TextWrapped("%s", r.note.c_str());
}

// Sketch (user, 2026-11-30: "a tab to build only roads and bus stations - empty blocks, a draft for the player to
// place everything himself"): the same plan, but the build puts up only its streets and its stops / bus stations.
void TabSketch() {
    ImGui::TextWrapped("%s", T("Набросок: строятся только улицы и остановки / автостанции плана — кварталы остаются пустыми, дома, службы, дорожки и сети вы ставите сами."));
    ImGui::Checkbox(T("строить только улицы и остановки"), &g_sketch);
    ImGui::TextDisabled(T("Вид остановки (обычная или автостанция) — во вкладке «Дороги»."));
    if (g_area.ok && !g_plan.roads.empty()) {
        int stops = (int)std::count_if(g_plan.buildings.begin(), g_plan.buildings.end(), [](const Placed& b) { return b.stop; });
        ImGui::Text(T("В наброске: улиц %.0f м, остановок %d"), g_plan.roadLength, stops);
    }
    ImGui::TextDisabled(T("Кнопка внизу панели строит набросок, пока галочка стоит."));
}
void TabRoads() {
    if (eng::InstantSupported()) {
        ImGui::SeparatorText(T("Покрытие"));
        const char* rk[] = { T("гравийная дорога"), T("асфальтовая дорога"), T("асфальтовая с тротуарами") };
        const char* pk[] = { T("тропинка"), T("гравийная дорожка"), T("асфальтовая дорожка") };
        ImGui::SetNextItemWidth(FitW(280)); ImGui::Combo(NL(T("улицы и подъезды")), &g_roadKind, rk, 3);
        ImGui::SetNextItemWidth(FitW(280)); ImGui::Combo(NL(T("дорожки")), &g_pathKind, pk, 3);
        ImGui::TextDisabled(T("Используется кнопкой «Построить всё сразу» внизу панели."));
        ImGui::TextDisabled(T("Зелёные точки — пешеходные входы зданий, оранжевые квадраты — подъезды для машин."));
        const ImVec4 red(0.65f, 0.1f, 0.1f, 1);
        if (g_plan.noRoad) ImGui::TextColored(red, g_plan.roads.empty() ? T("Зданиям нужна автодорога: %d — включите улицу ниже.") : T("Не удалось подвести автодорогу к зданиям: %d."), g_plan.noRoad);
        if (g_plan.noPath) ImGui::TextColored(red, T("Не удалось подвести дорожку к зданиям: %d."), g_plan.noPath);
    } else if (g_area.ok && !g_plan.buildings.empty()) {
        ImGui::SeparatorText(T("Построить в игре"));
        if (eng::AutoBuildActive()) {
            int done, failed, left; eng::AutoBuildStats(done, failed, left);
            char t[120]; snprintf(t, sizeof(t), T("Стоп  ·  кликов сделано %d, шагов осталось %d"), done, left);
            if (ImGui::Button(t, ImVec2(-FLT_MIN, 0))) eng::StopAutoBuild();
        } else {
            LineJob paths, roads, drives;
            for (auto& ps : g_plan.paths) AddLine(paths, ps.u1, ps.v1, ps.u2, ps.v2);
            for (auto& rd : g_plan.roads) AddLine(roads, rd.u1, rd.v1, rd.u2, rd.v2);
            for (auto& rd : g_plan.drives) AddLine(drives, rd.u1, rd.v1, rd.u2, rd.v2);
            if (!g_plan.roads.empty()) LineButton(T("улицы"), T("тип дороги"), roads);
            if (!g_plan.drives.empty()) LineButton(T("подъезды к зданиям"), T("тип дороги (подъезд можно попроще)"), drives);
            LineButton(T("дорожки"), T("тип пешеходной дорожки"), paths);
        }
        ImGui::TextDisabled(T("Зелёные точки — пешеходные входы зданий, оранжевые квадраты — подъезды для машин."));
        const ImVec4 red(0.65f, 0.1f, 0.1f, 1);
        if (g_plan.noRoad) ImGui::TextColored(red, g_plan.roads.empty() ? T("Зданиям нужна автодорога: %d — включите улицу ниже.") : T("Не удалось подвести автодорогу к зданиям: %d."), g_plan.noRoad);
        if (g_plan.noPath) ImGui::TextColored(red, T("Не удалось подвести дорожку к зданиям: %d."), g_plan.noPath);
    }
    ImGui::SeparatorText(T("Улица через район"));
    const char* types[] = { T("без дороги (только дорожки)"), T("улица, 2 полосы"), T("проспект, 4 полосы") };
    ImGui::SetNextItemWidth(FitW(280));
    if (ImGui::Combo(NL(T("тип дороги")), &g_roadType, types, 3)) g_dirty = true;
    if (ImGui::Checkbox(T("вторая улица поперёк (перекрёсток в середине)"), &g_crossRoad)) g_dirty = true;
    if (ImGui::SliderFloat(NL(T("улица через каждые, м (0 — одна)")), &g_streetGap, 0.0f, 600.0f, "%.0f")) { if (g_streetGap < 80) g_streetGap = 0; g_dirty = true; }
    ImGui::TextDisabled(T("Вдоль улицы идут тротуары, дорожки кварталов сходятся к переходу у остановки."));

    ImGui::SeparatorText(T("Остановки"));
    if (ImGui::Checkbox(T("расставлять остановки автоматически"), &g_autoStops) && g_autoStops) { g_stops.resize(1); g_dirty = true; }
    ImGui::SetItemTooltip(T("Пока есть дома дальше пешей доступности, мод добавляет остановку и заново делит главную улицу поровну между всеми.\nПеретаскивание или ручное добавление выключает это."));
    {
        const auto& all = catalog::All();
        // the name with how many passengers wait there at once (user, 2026-11-29: "a choice between the bus stop for up to
        // 200 people and bus stations that hold more"), read from the type's ini ($STORAGE RESOURCE_TRANSPORT_PASSANGER)
        auto paxOf = [](const char* id) {
            static std::map<std::string, int> cache;
            auto it = cache.find(id); if (it != cache.end()) return it->second;
            int n = 0;
            if (FILE* f = _wfopen((GameDir() + L"media_soviet\buildings_types\\" + std::wstring(id, id + strlen(id)) + L".ini").c_str(), L"r")) {
                char line[256];
                while (fgets(line, sizeof line, f)) if (const char* q = strstr(line, "RESOURCE_TRANSPORT_PASSANGER")) { n = atoi(q + 28); break; }
                fclose(f);
            }
            return cache[id] = n;
        };
        auto nameOf = [&](const char* id) -> std::string {
            std::string nm = id; for (auto& t : all) if (t.id == id) { nm = t.name; break; }
            if (int n = paxOf(id)) { char buf[64]; snprintf(buf, sizeof buf, T(" — до %d пассажиров"), n); nm += buf; }
            return nm;
        };
        std::string cur = kStopIds[g_stopKind][0] ? nameOf(kStopIds[g_stopKind]) : std::string(T("только отметить место"));
        ImGui::SetNextItemWidth(FitW(280));
        if (ImGui::BeginCombo(NL(T("вид остановки")), cur.c_str())) {
            for (int k = 0; k < kStopCount; ++k) {
                std::string nm = kStopIds[k][0] ? nameOf(kStopIds[k]) : std::string(T("только отметить место"));
                if (ImGui::Selectable(nm.c_str(), k == g_stopKind)) { g_stopKind = k; g_dirty = true; }
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip(T("Остановка ставится прямо на улицу: дорога проходит сквозь неё.\nТроллейбусной нужна контактная сеть, трамвайной — рельсы на улице:\nвыберите им подходящее покрытие улицы ниже."));
    }
    ImGui::BeginDisabled(g_roadType == 0 || !g_area.ok);
    int removeAt = -1;
    for (size_t i = 0; i < g_stops.size(); ++i) {
        ImGui::PushID((int)i);
        ImGui::BulletText(T("Остановка %d"), (int)i + 1);
        if (g_stops.size() > 1) { FlowSameLine(BtnW(T("убрать"), true)); if (ImGui::SmallButton(T("убрать"))) removeAt = (int)i; }
        ImGui::PopID();
    }
    if (removeAt >= 0) { g_stops.erase(g_stops.begin() + removeAt); g_dirty = true; }
    if (ImGui::Button(T("Добавить остановку")) && g_stops.size() < 8) {
        g_autoStops = false;
        float L = g_area.minU, R = g_area.maxU;
        PolyScan(g_area.local, g_roadV, L, R);
        g_stops.push_back(L + (R - L) * (0.25f + 0.5f * (float)(g_stops.size() % 2)));
        g_dirty = true;
    }
    ImGui::EndDisabled();
    ImGui::TextDisabled(T("Остановку (синий кружок на карте) можно перетащить мышью:\nулица пройдёт через неё, район перестроится."));

    ImGui::SeparatorText(T("Пешая доступность"));
    ImGui::SetNextItemWidth(FitW(280));
    if (ImGui::SliderFloat(NL(T("сколько идут до остановки, м")), &g_walk, 150.0f, 900.0f, "%.0f")) g_dirty = true;
    ImGui::TextDisabled(T("Дома дальше этого расстояния обводятся красным."));
}

void TabUtils() {
    ImGui::TextWrapped(T("По правилам игры: дома берут воду, тепло и свет от узла в радиусе обслуживания, к самим домам линии не нужны. Труба соединяет только два здания, поэтому узлы висят на распределителях, а те идут цепочкой; провод среднего напряжения идёт от трансформатора прямо к подстанции (до 6 на трансформатор). Начало каждой цепочки и высокую сторону трансформатора подключаете вы — к своему источнику. Радиусы взяты из кода игры: вода, канализация и электричество 250 м, отопление 380 м (по прямой)."));
    ImGui::Spacing();
    int people = g_plan.capacity;
    for (int k = 0; k < 4; ++k) {
        ImGui::PushID(k);
        ImGui::PushStyleColor(ImGuiCol_CheckMark, ImGui::ColorConvertU32ToFloat4(kUtilCol[k]));
        if (ImGui::Checkbox(T(kUtilName[k]), &g_utilBuild[k])) { g_dirty = true; g_utilShow[k] = g_utilBuild[k]; }
        ImGui::PopStyleColor();
        FlowSameLine(CheckW(T("показывать"))); ImGui::Checkbox(T("показывать"), &g_utilShow[k]);
        if (k == 3) { FlowSameLine(CheckW(T("кабель под землёй"))); ImGui::Checkbox(T("кабель под землёй"), &g_powerUnder); FlowSameLine(CheckW(T("своя подстанция"))); if (ImGui::Checkbox(T("своя подстанция"), &g_powerTrafo)) g_dirty = true; }
        if (ImGui::Checkbox(T("учитывать уже стоящие узлы (свои или поставлю сам)"), &g_utilExisting[k])) g_dirty = true;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(T("Узлы этой сети, которые уже стоят рядом, обслуживают дома в своём радиусе —\nтам план новых узлов не ставит. Чтобы поставить узел самому, поставьте его и пересоберите план."));
        ImGui::SetNextItemWidth(FitW(200));
        if (ImGui::SliderFloat(NL(T("радиус узла, м")), &g_utilRadius[k], 60.0f, 600.0f, "%.0f")) g_dirty = true;
        ImGui::SetNextItemWidth(FitW(120));
        if (k < 2) ImGui::TextDisabled(T("Нагрузка по формуле игры: жилой дом — жители × 0,045; службы — (рабочие + специалисты) × 0,02."));
        else ImGui::TextDisabled(k == 2 ? T("Нагрузка по формуле игры: жилой дом — жители × 0,7; службы — по рабочим и посетителям.")
                                          : T("Нагрузка по формуле игры: жилой дом — жители × 0,002 МВт; службы — по рабочим и посетителям, не меньше 0,05 МВт."));
        if (g_utilBuild[k] && g_area.ok && !g_plan.buildings.empty()) {
            int nodes = (int)g_plan.utilNodes[k].size(), helpers = 0;
            for (auto& b : g_plan.buildings) if (b.net == k && b.role == 1) ++helpers;
            ImGui::Text(T("Узлов (%s): %d  ·  %s: %d  ·  линий %.0f м  ·  нагрузка %.0f %s"), T(kUtilNode[k]), nodes,
                        k == 3 ? T("трансформаторов") : T("распределителей"), helpers, g_plan.utilLen[k], g_plan.utilDemand[k], T(kUtilUnit[k]));
            if (g_plan.utilUncovered[k]) ImGui::TextColored(ImVec4(0.65f, 0.1f, 0.1f, 1), T("Вне радиуса зданий: %d."), g_plan.utilUncovered[k]);
            if (k >= 2 && nodes > 0) {
                float cap = 0; for (auto& t : catalog::All()) { if (k == 2 && t.id == "heating_endstation_small") cap = t.heatCap; if (k == 3 && t.id == "eletric_substation") cap = t.powerCap; }
                ImGui::Text(T("Спрос района %.*f %s · самый загруженный узел %.0f %% (игра предупреждает с 90 %%, ёмкость узла %g)"),
                            k == 3 ? 2 : 0, g_plan.utilDemand[k], T(kUtilUnit[k]), g_plan.utilMaxLoad[k] * 100, cap);
                if (g_plan.utilOverloaded[k]) ImGui::TextColored(ImVec4(0.65f, 0.1f, 0.1f, 1), T("Перегружено узлов: %d."), g_plan.utilOverloaded[k]);
                if (k == 3) {   // what the district actually draws at night: services add the lighting half
                    float night = 0;
                    for (auto& b : g_plan.buildings) night += catalog::All()[b.type].powerNight;
                    ImGui::TextDisabled(T("Ночью район берёт из сети до %.2f МВт (освещение служб); ёмкость узлов это не меняет — учитывайте для электростанции."), night);
                }
            }
            if (g_plan.utilNoLine[k]) ImGui::TextColored(ImVec4(0.65f, 0.1f, 0.1f, 1), T("Не удалось проложить соединений: %d."), g_plan.utilNoLine[k]);
        }
        ImGui::Separator();
        ImGui::PopID();
    }
    if (ImGui::Checkbox(T("связать узлы трубами через распределители (опыт: игра гнёт такие трубы петлями)"), &g_utilChain)) g_dirty = true;
    ImGui::TextDisabled(T("Отмеченные сети ставятся вместе со всем планом кнопкой мгновенной постройки. Каждый узел воды, канализации и тепла подключите к своей магистрали сами."));
}

void Footer() {
    ImGui::Separator();
    const ImVec4 red(0.65f, 0.1f, 0.1f, 1);
    if (!g_area.ok) ImGui::TextDisabled(T("Нарисуйте участок на карте."));
    else if (g_plan.buildings.empty()) ImGui::TextColored(red, T("Ничего не поместилось: отметьте дома, увеличьте участок или допустимый перепад."));
    else {
        ImGui::Text(T("Домов %d  ·  мест %d из %d  ·  служб %d"), g_plan.houses, g_plan.capacity, EffPopulation(), g_plan.services);
        ImGui::Text(T("Свободных жителей ≈ %d (без работающих в службах района: %d мест × 3,1)"), std::max(0, g_plan.capacity - (int)(g_plan.jobs * 3.1f)), g_plan.jobs);
        ImGui::Text(T("Дорог %.0f м  ·  дорожек %.0f м  ·  срезать %.0f м³  ·  насыпать %.0f м³"), g_plan.roadLength, g_plan.pathLength, g_plan.cut, g_plan.fill);
        ImGui::Text(T("Рабочих мест в службах %d  ·  работников ≈ %d (60 %% жителей)"), g_plan.jobs, g_plan.capacity * 6 / 10);
        {   // people left for industry: 95 % occupancy, 60 % of residents work, minus the district's own services
            int freeW = (int)(g_plan.capacity * 0.95f * 0.6f) - g_plan.jobs;
            ImGui::Text(T("Свободных рабочих для промышленности ≈ %d (95 %% заселения, минус службы района)"), std::max(0, freeW));
        }
        if (g_plan.localOnly) ImGui::TextColored(red, "%s", T("Участок мал: городские службы не поставлены, чтобы вместить жителей."));
        if (g_autoHouse && !g_autoNote.empty()) ImGui::TextDisabled(T("Дома подобраны автоматически: %s"), g_autoNote.c_str());
        if (!g_crossPending.empty() || g_crossDone)
            ImGui::TextDisabled(T("Переходы дорожек через улицы: готово %d, ждут достройки улиц %d (мод пробует каждые 30 с)"), g_crossDone, (int)g_crossPending.size());
        if (g_plan.maxWalkToStop >= 0) {
            if (g_plan.farHouses) ImGui::TextColored(red, T("Пешком до остановки до %.0f м — %d домов дальше %.0f м (обведены красным), добавьте остановку."), g_plan.maxWalkToStop, g_plan.farHouses, g_walk);
            else if (g_plan.maxWalkToShop >= 0) ImGui::Text(T("Пешком по дорожкам и улицам: до остановки не дальше %.0f м  ·  до магазина не дальше %.0f м"), g_plan.maxWalkToStop, g_plan.maxWalkToShop);
            else ImGui::Text(T("Пешком по дорожкам и улицам: до остановки не дальше %.0f м  ·  магазина в плане нет"), g_plan.maxWalkToStop);
        } else if (g_plan.maxWalkToShop >= 0) ImGui::Text(T("До магазина не дальше %.0f м"), g_plan.maxWalkToShop);
        if (g_plan.walkUnjoined) ImGui::TextColored(red, T("Домов без запланированного пути к остановке: %d (расстояние оценено по прямой)"), g_plan.walkUnjoined);
        {   // Soviet micro-district norms (SNiP II-60-75): shop 400, kindergarten 350, school 500 m
            const char* kName[3] = { T("магазина"), T("детсада"), T("школы") };
            static const float kR[3] = { 400, 350, 500 };
            for (int k = 0; k < 3; ++k) if (g_plan.normWalk[k] >= 0) {
                if (g_plan.normFar[k]) ImGui::TextColored(red, T("До %s до %.0f м: %d домов дальше нормы %.0f м"), kName[k], g_plan.normWalk[k], g_plan.normFar[k], kR[k]);
                else ImGui::Text(T("До %s не дальше %.0f м (норма %.0f м)"), kName[k], g_plan.normWalk[k], kR[k]);
            }
        }
        if (g_plan.unplaced > 0) ImGui::TextColored(red, T("Вмещается около %d жит., не влезло зданий: %d — нужен участок больше."), g_plan.capacity, g_plan.unplaced);
        else if (g_plan.steepSkipped > 0 || g_plan.busySkipped > 0) ImGui::TextDisabled(T("Обойдено: крутые места %d раз, существующая застройка %d раз."), g_plan.steepSkipped, g_plan.busySkipped);
        if (g_plan.steepCut > 0) ImGui::TextDisabled(T("Улицы обходят крутые места (> 15 %%): не проложено %.0f м."), g_plan.steepCut);
        if (g_plan.joinedRoads || g_plan.droppedRoads) ImGui::TextDisabled(T("Дороги игры: %d концов улиц подведено к ним, %d отрезков плана уже построено."), g_plan.joinedRoads, g_plan.droppedRoads);
    }
    if (g_polOk) {
        if (g_polA > 0.001f || g_polB > 0.001f) ImGui::TextColored(ImVec4(0.65f, 0.1f, 0.1f, 1), T("Загрязнение воздуха над участком: %.3f / %.3f (сетка игры, 200 м) — жителям вредно."), g_polA, g_polB);
        else ImGui::TextDisabled(T("Воздух над участком чистый (сетка загрязнения игры)."));
    }
    if (ImGui::Button(T("Пересобрать план"), ImVec2(-FLT_MIN, 0))) {
        if (!g_area.ok) snprintf(g_rebuildNote, sizeof(g_rebuildNote), T("Сначала нарисуйте участок на карте."));
        else { g_dirty = g_areaChanged = true; g_planBuilt = false; ++g_rebuilds; g_rebuildNote[0] = 0; }
    }
    if (g_rebuildNote[0]) ImGui::TextDisabled("%s", g_rebuildNote);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(T("Заново читает рельеф и расставляет здания, улицу и дорожки по всему участку."));
    static bool levelling = false;
    int pending = eng::LevelPending();
    if (levelling && !pending) { levelling = false; g_dirty = g_areaChanged = true; }
    bool canLevel = g_area.ok && !g_plan.buildings.empty() && !pending;
    ImGui::BeginDisabled(!canLevel);
    char lbl[96];
    if (pending) snprintf(lbl, sizeof(lbl), T("Выравниваю… осталось точек: %d"), pending);
    else snprintf(lbl, sizeof(lbl), T("Выровнять землю под зданиями (сразу, бесплатно)"));
    if (ImGui::Button(lbl, ImVec2(-FLT_MIN, 0))) {
        std::vector<V3> pts;
        for (auto& b : g_plan.buildings)
            for (float du = -b.w / 2; du <= b.w / 2 + 0.01f; du += 2.5f)
                for (float dv = -b.d / 2; dv <= b.d / 2 + 0.01f; dv += 2.5f) {
                    V3 w = LocalToWorld(g_area, b.u + du, b.v + dv, 0);
                    pts.push_back({ w.x, b.pad, w.z });
                }
        eng::QueueLevel(pts);
        levelling = true;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip(T("Землю под зданиями плана сразу ставит на высоту площадок. Бесплатно, без техники; отменить нельзя — сохранитесь заранее."));
    // Building in the game. The game's own build tool does the work: the player picks a building in the game's
    // build menu, the mod notices which one, turns it as the plan says, puts the game's cursor on every spot of
    // that type and clicks; then it asks for the next type.
    if (eng::InstantSupported() && g_area.ok) InstantUi();
    else {
        static bool seq = false, seqRunning = false;
        static int seqType = -1; static DWORD seqSince = 0;
        static std::vector<int> seqDone;
        const auto& all = catalog::All();
        auto lower = [](std::string v) { for (auto& ch : v) ch = (char)tolower((unsigned char)ch); return v; };
        auto spots = [&](int type, std::vector<V3>& pos, std::vector<float>& rot) {
            for (auto& b : g_plan.buildings) {
                if (b.type != type) continue;
                V3 w = LocalToWorld(g_area, b.u, b.v, 0);
                if (eng::Occupied(w.x, w.z) & 1) continue;              // already built
                pos.push_back(LocalToWorld(g_area, b.ou, b.ov, 0));     // the game's cursor holds the model origin
                rot.push_back(g_buildRotSign * (atan2f(g_area.uz, g_area.ux) + b.rot * kPi / 2 + b.tilt));
            }
        };
        auto start = [&](int type) {
            std::vector<V3> pos; std::vector<float> rot; spots(type, pos, rot);
            if (pos.empty()) return false;
            ImVec2 ds = ImGui::GetIO().DisplaySize;
            eng::StartAutoBuild(pos, rot, PixelSize().x, PixelSize().y);
            return true;
        };
        std::vector<int> types; int total = 0;      // types that still have free spots, in plan order
        for (auto& b : g_plan.buildings) {
            if (std::find(types.begin(), types.end(), b.type) != types.end()) continue;
            if (std::find(seqDone.begin(), seqDone.end(), b.type) != seqDone.end()) continue;
            std::vector<V3> pos; std::vector<float> rot; spots(b.type, pos, rot);
            if (!pos.empty()) { types.push_back(b.type); total += (int)pos.size(); }
        }

        if (eng::AutoBuildActive()) {
            int done, failed, left; eng::AutoBuildStats(done, failed, left);
            char t[160]; snprintf(t, sizeof(t), T("Стоп  ·  поставлено %d, не вышло %d, осталось %d"), done, failed, left);
            if (ImGui::Button(t, ImVec2(-FLT_MIN, 0))) { eng::StopAutoBuild(); seq = false; }
        } else if (seq) {
            if (seqRunning) { seqRunning = false; seqDone.push_back(seqType); seqType = -1; }      // one type finished
            else if (types.empty()) seq = false;
            else {
                if (std::find(types.begin(), types.end(), seqType) == types.end()) { seqType = types[0]; seqSince = GetTickCount(); }
                ImGui::TextColored(ImVec4(0.573f, 0.176f, 0.149f, 1), T("Выберите в меню стройки игры: %s"), all[seqType].name.c_str());
                ImGui::SetItemTooltip(T("Обычно мод сам замечает выбор и начинает ставить. Если не заметил — нажмите «Уже выбрано — ставить»."));
                DWORD tick = 0;
                std::string cur = lower(eng::SelectedType(&tick));
                bool cursor = eng::CursorActive();
                if (cursor && tick > seqSince && cur == lower(all[seqType].id)) { if (start(seqType)) seqRunning = true; }
                float w3 = (ImGui::GetContentRegionAvail().x - 16) / 3;
                ImGui::BeginDisabled(!cursor);
                if (ImGui::Button(T("Уже выбрано — ставить"), ImVec2(w3 * 1.4f, 0))) { if (start(seqType)) seqRunning = true; }
                ImGui::EndDisabled();
                FlowSameLine(BtnW(T("Пропустить"), false));
                if (ImGui::Button(T("Пропустить"), ImVec2(w3 * 0.8f, 0))) { seqDone.push_back(seqType); seqType = -1; }
                FlowSameLine(BtnW(T("Стоп"), false));
                if (ImGui::Button(T("Стоп"), ImVec2(-FLT_MIN, 0))) seq = false;
            }
        } else if (!types.empty() || !seqDone.empty()) {
            char t[160];
            if (types.empty()) snprintf(t, sizeof(t), T("Повторить для пропущенных и не вставших зданий"));
            else snprintf(t, sizeof(t), T("Построить в игре всё по очереди — %d зданий"), total);
            if (ImGui::Button(t, ImVec2(-FLT_MIN, 0))) { seq = !types.empty(); seqRunning = false; seqType = -1; seqDone.clear(); }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip(T("Поставьте камеру так, чтобы весь участок был на экране, и не двигайте её.\nМод по очереди называет здание — выберите его в игровом меню строительства.\nДальше он сам поворачивает здание как на плане, наводит игровой курсор и кликает\nво всех местах этого типа, затем называет следующее. Платит игра как обычно.\nНа неровном месте мод удерживает кнопку, чтобы игра выровняла площадку."));
        } else if (!g_plan.buildings.empty()) ImGui::TextDisabled(T("Все здания плана уже стоят в игре."));
    }
}

void Panel() {
    ImGui::SetNextWindowSize(ImVec2(660, 680), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(70, 110), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(320, 360), ImVec2(1400, 1400));   // narrow cards allowed: labels wrap above widgets (NL)
    if (!ImGui::Begin("##dp_panel3", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar)) { ImGui::End(); return; } WrapText();

    // header band like the game windows: dark red strip with a centred caption
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 wp = ImGui::GetWindowPos(); float ww = ImGui::GetWindowWidth();
    const float hh = 36;
    dl->AddRectFilled(wp, ImVec2(wp.x + ww, wp.y + hh), IM_COL32(146, 45, 38, 255), ImGui::GetStyle().WindowRounding, ImDrawFlags_RoundCornersTop);
    const char* title = T(":: Планировщик квартала ::");
    ImVec2 ts = ImGui::CalcTextSize(title);
    dl->AddText(ImVec2(wp.x + (ww - ts.x) / 2, wp.y + (hh - ts.y) / 2), IM_COL32(255, 244, 222, 255), title);
    TitleVersion(true);
    ImGui::SetCursorPos(ImVec2(ww - 32, 6));
    if (ImGui::InvisibleButton("##close", ImVec2(24, 24))) g_open = false;
    ImU32 xc = ImGui::IsItemHovered() ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 230, 200, 200);
    ImVec2 c(wp.x + ww - 20, wp.y + 18);
    dl->AddLine(ImVec2(c.x - 6, c.y - 6), ImVec2(c.x + 6, c.y + 6), xc, 2.5f);
    dl->AddLine(ImVec2(c.x - 6, c.y + 6), ImVec2(c.x + 6, c.y - 6), xc, 2.5f);
    ImGui::SetCursorPos(ImVec2(ImGui::GetStyle().WindowPadding.x, hh + 8));

    if (!eng::Ready()) ImGui::TextColored(ImVec4(0.65f, 0.1f, 0.1f, 1), T("Загрузите карту или сохранение, чтобы выбрать участок."));
    if (!eng::InstantSupported()) ImGui::TextColored(ImVec4(0.65f, 0.1f, 0.1f, 1), T("Эта версия игры не поддерживается: постройка выключена, планирование работает. Обновите мод или игру."));

    // the summary and the build buttons below the tabs grew past a fixed height and were cut off: they get their own
    // scrolling area, about 40 % of the window
    float footer = std::max(180.0f, ImGui::GetContentRegionAvail().y * 0.42f);
    if (ImGui::BeginTabBar("##tabs")) {
        struct { const char* name; void (*fn)(); } tabs[] = { { T("Участок"), TabArea }, { T("Дома"), TabHouses }, { T("Службы"), TabServices }, { T("Дороги"), TabRoads }, { T("Сети"), TabUtils }, { T("Парки"), TabParks } , { T("Готовые"), ReadyDistrictsUi }, { T("Набросок"), TabSketch } };   // settings and industry: their own buttons (industry left the housing panel, user 2026-11-29)
        for (auto& t : tabs) {
            if (!ImGui::BeginTabItem(t.name)) continue;
            ImGui::BeginChild("##body", ImVec2(0, std::max(120.0f, ImGui::GetContentRegionAvail().y - footer))); WrapText();
            t.fn();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::BeginChild("##footer", ImVec2(0, 0), ImGuiChildFlags_None); WrapText();
    Footer();
    ImGui::EndChild();
    ImGui::End();
}

// Square paper button in the style of the game's left toolbar, with a small "houses" pictogram.
ImVec2 g_togglePos(10, 800);
void ToggleButton() {
    ImGuiIO& io = ImGui::GetIO();
    const float sz = 54;
    // first start (no DistrictPlanner.ini): the column of 8 buttons on the right, under the game's top bar (it was at
    // 80 % of the height on the left - over the game's toolbar and half off the screen, clean install 2026-12-05)
    const float colH = 8 * (sz + 4) + 8;
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - sz - 50, std::max(60.0f, io.DisplaySize.y * 0.21f)), ImGuiCond_FirstUseEver);
    // the whole column always stays on the screen (saved position from a bigger window / another resolution)
    static bool seen = false;                      // g_togglePos is real only after the first frame
    if (seen && io.DisplaySize.y > colH && (g_togglePos.y + colH > io.DisplaySize.y || g_togglePos.x + sz + 8 > io.DisplaySize.x || g_togglePos.x < 0 || g_togglePos.y < 0))
        ImGui::SetNextWindowPos(ImVec2(std::clamp(g_togglePos.x, 0.0f, io.DisplaySize.x - sz - 8), std::clamp(g_togglePos.y, 0.0f, io.DisplaySize.y - colH)), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4, 4));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    ImGui::Begin("##dp_toggle2", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    ImVec2 p = ImGui::GetCursorScreenPos();
    g_togglePos = ImGui::GetWindowPos(); seen = true;
    static bool dragged = false;
    ImGui::InvisibleButton("##toggle", ImVec2(sz, sz));
    if (ImGui::IsItemActivated()) dragged = false;
    if (ImGui::IsItemActive() && (dragged || ImGui::IsMouseDragging(0, 5.0f))) {
        dragged = true;
        ImVec2 wpos = ImGui::GetWindowPos();
        ImGui::SetWindowPos(ImVec2(std::clamp(wpos.x + io.MouseDelta.x, 0.0f, io.DisplaySize.x - sz - 8),
                                   std::clamp(wpos.y + io.MouseDelta.y, 0.0f, io.DisplaySize.y - sz - 8)));
    }
    if (ImGui::IsItemDeactivated() && !dragged) g_open = !g_open;
    bool hov = ImGui::IsItemHovered();
    ImGui::SetItemTooltip(T("Планировщик квартала (F8). Можно перетащить."));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 q(p.x + sz, p.y + sz);
    dl->AddRectFilled(ImVec2(p.x + 2, p.y + 3), ImVec2(q.x + 2, q.y + 3), IM_COL32(0, 0, 0, 70), 5);
    dl->AddRectFilled(p, q, g_open ? IM_COL32(250, 236, 200, 255) : hov ? IM_COL32(246, 234, 206, 255) : IM_COL32(233, 222, 196, 255), 5);
    dl->AddRect(p, q, g_open ? IM_COL32(146, 45, 38, 255) : IM_COL32(120, 92, 62, 255), 5, 0, g_open ? 3.0f : 1.5f);
    const ImU32 wall = IM_COL32(120, 92, 62, 255), roof = IM_COL32(146, 45, 38, 255), win = IM_COL32(250, 240, 215, 255);
    auto block = [&](float x, float y, float w, float h) {      // apartment block with a roof line and windows
        dl->AddRectFilled(ImVec2(p.x + x, p.y + y), ImVec2(p.x + x + w, p.y + y + h), wall);
        dl->AddRectFilled(ImVec2(p.x + x - 1, p.y + y - 3), ImVec2(p.x + x + w + 1, p.y + y), roof);
        for (float wy = y + 4; wy + 4 < y + h; wy += 7)
            for (float wx = x + 3; wx + 4 <= x + w - 2; wx += 6)
                dl->AddRectFilled(ImVec2(p.x + wx, p.y + wy), ImVec2(p.x + wx + 3, p.y + wy + 4), win);
    };
    block(9, 22, 15, 24); block(28, 13, 17, 33);
    dl->AddLine(ImVec2(p.x + 6, p.y + 47), ImVec2(q.x - 6, p.y + 47), wall, 2.0f);
    ButtonGameIcon(dl, p, sz, "maintab_makecity.png", g_open, IM_COL32(146, 45, 38, 255));
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

// Debug aid: creating DistrictPlanner.selftest next to the game exe (even while the game runs) outlines a
// district in front of the camera without any input and writes the numbers to the log.
int g_selfTest = 0;
void SelfTest() {
    static int tick = 0;
    if (++tick % 120 != 0 || !eng::Ready()) return;
    std::wstring ptFlag = GameDir() + L"DistrictPlanner.pathtest";     // debug: draw the longest plan footpath with the selected game tool
    if (GetFileAttributesW(ptFlag.c_str()) != INVALID_FILE_ATTRIBUTES) {
        LineJob job;
        {   // the file may hold the line mode (0, 1, 2) and how many of the last plan lines to draw (the newest are the house links)
            FILE* f = _wfopen(ptFlag.c_str(), L"r"); int m = -1, n = 0;
            if (f) { char btn[64] = ""; if (fscanf(f, "%d %d %63s", &m, &n, btn) >= 1 && m >= 0 && m <= 2) g_lineMode = m; if (btn[0]) strcpy(eng::g_scriptButton, btn); fclose(f); }
            size_t from = n > 0 && (size_t)n < g_plan.paths.size() ? g_plan.paths.size() - n : 0;
            for (size_t k = from; k < g_plan.paths.size(); ++k) { auto& ps = g_plan.paths[k]; AddLine(job, ps.u1, ps.v1, ps.u2, ps.v2); }
        }
        DeleteFileW(ptFlag.c_str());
        Log("pathtest: mode %d, %d lines, %d skipped (hidden or off screen)", g_lineMode, job.lines, job.skipped);
        ImVec2 d = PixelSize();
        if (job.lines) eng::StartScript(job.pos, job.action, job.frames, d.x, d.y);
    }
    std::wstring tlFlag = GameDir() + L"DistrictPlanner.tool";         // debug: select a game tool by name and log the path calls
    if (GetFileAttributesW(tlFlag.c_str()) != INVALID_FILE_ATTRIBUTES) {
        char nm[96] = ""; FILE* f = _wfopen(tlFlag.c_str(), L"r"); if (f) { fscanf(f, "%95s", nm); fclose(f); }
        DeleteFileW(tlFlag.c_str());
        eng::InstallPathLogging();
        if (nm[0]) eng::DebugSetTool(nm);
    }
    if (GetFileAttributesW((GameDir() + L"DistrictPlanner.darkness").c_str()) != INVALID_FILE_ATTRIBUTES) eng::LogDarkness();
    if (GetFileAttributesW((GameDir() + L"DistrictPlanner.replan").c_str()) != INVALID_FILE_ATTRIBUTES) { DeleteFileW((GameDir() + L"DistrictPlanner.replan").c_str()); g_dirty = true; }
    std::wstring dlFlag = GameDir() + L"DistrictPlanner.dumpload";
    if (GetFileAttributesW(dlFlag.c_str()) != INVALID_FILE_ATTRIBUTES) { DeleteFileW(dlFlag.c_str()); eng::DebugDumpLoad(); }
    { std::wstring f = GameDir() + L"DistrictPlanner.roaddump"; if (GetFileAttributesW(f.c_str()) != INVALID_FILE_ATTRIBUTES) { DeleteFileW(f.c_str()); eng::DebugDumpRoads(); } }
    std::wstring stFlag = GameDir() + L"DistrictPlanner.straight";
    if (GetFileAttributesW(stFlag.c_str()) != INVALID_FILE_ATTRIBUTES) {
        int m = 1; FILE* f = _wfopen(stFlag.c_str(), L"r"); if (f) { fscanf(f, "%d", &m); fclose(f); }
        DeleteFileW(stFlag.c_str()); eng::SetStraightLines(m != 0);
    }
    std::wstring smFlag = GameDir() + L"DistrictPlanner.snapmode";     // debug: footpath snap mode for A/B tests
    if (GetFileAttributesW(smFlag.c_str()) != INVALID_FILE_ATTRIBUTES) {
        int m = 1; FILE* f = _wfopen(smFlag.c_str(), L"r"); if (f) { fscanf(f, "%d", &m); fclose(f); }
        DeleteFileW(smFlag.c_str()); eng::SetPathSnapMode(m);
    }
    {   // debug: file DistrictPlanner.lookat "x z" moves the view so that the world point is in the middle of the screen
        static bool on = false;
        FILE* f = _wfopen((GameDir() + L"DistrictPlanner.lookat").c_str(), L"r");
        if (f) {
            float x = 0, z = 0; fscanf(f, "%f %f", &x, &z); fclose(f); DeleteFileW((GameDir() + L"DistrictPlanner.lookat").c_str()); on = false;
            if (!on) {
                V3 now;
                if (eng::LookAtNow(now)) { ViewGoTo(x, z); on = true; Log("lookat %.0f %.0f (view was at %.0f %.0f)", x, z, now.x, now.z); }
            }
        } else on = false;
    }
    if (DeleteFileW((GameDir() + L"DistrictPlanner.camfind").c_str())) eng::DebugCamFind();
    ViewCheckTick();
    if (DeleteFileW((GameDir() + L"DistrictPlanner.brushtest").c_str())) {   // debug: paint two 40 m discs at the view centre and close the brush
        V3 c; if (eng::LookAtNow(c)) {
            g_brushCells.clear();
            for (int d = 0; d < 2; ++d) for (int j = -8; j <= 8; ++j) for (int i = -8; i <= 8; ++i)
                if (i * i + j * j <= 64) { std::pair<int, int> cc{ (int)floorf(c.x / 5) + i + d * 10, (int)floorf(c.z / 5) + j }; if (std::find(g_brushCells.begin(), g_brushCells.end(), cc) == g_brushCells.end()) g_brushCells.push_back(cc); }
            g_pick = true; FinishBrush();
            Log("brushtest: area ok %d, %d points, %.1f ha", (int)g_area.ok, (int)g_area.pts.size(), g_area.sqm / 10000.0f);
        }
    }
    if (DeleteFileW((GameDir() + L"DistrictPlanner.arccheck").c_str())) {     // debug: how bent are the game's road pieces in the area
        std::vector<std::vector<V3>> L; eng::ListNetLines(0xf7a0, L);
        int n = 0;
        for (auto& l : L) {
            if (l.size() < 2) continue;
            V2 p = WorldToLocal(g_area, l[0]);
            if (p.u < g_area.minU - 20 || p.u > g_area.maxU + 20 || p.v < g_area.minV - 20 || p.v > g_area.maxV + 20) continue;
            const V3 &s0 = l.front(), &s1 = l.back();
            float cx = s1.x - s0.x, cz = s1.z - s0.z, cl = std::max(0.01f, sqrtf(cx * cx + cz * cz)), dev = 0;
            for (auto& q : l) dev = std::max(dev, fabsf((q.x - s0.x) * cz - (q.z - s0.z) * cx) / cl);
            if (dev > 0.5f && n++ < 30) Log("arccheck: piece %.0f %.0f -> %.0f %.0f, %d points, bends %.1f m off its chord", s0.x, s0.z, s1.x, s1.z, (int)l.size(), dev);
        }
        Log("arccheck: %d bent pieces in the area", n);
    }
    if (DeleteFileW((GameDir() + L"DistrictPlanner.jointest").c_str()) && g_area.ok && eng::InstantSupported()) JoinTest(0);
    if (DeleteFileW((GameDir() + L"DistrictPlanner.jointest1").c_str()) && g_area.ok && eng::InstantSupported()) JoinTest(1);
    if (DeleteFileW((GameDir() + L"DistrictPlanner.jointest2").c_str()) && g_area.ok && eng::InstantSupported()) JoinTest(2);
    std::wstring inFlag = GameDir() + L"DistrictPlanner.instant";      // debug: place the first N plan buildings by direct game calls
    if (!g_planBusy && !g_dirty && GetFileAttributesW(inFlag.c_str()) != INVALID_FILE_ATTRIBUTES) {   // waits for the plan
        {   char w[16] = {}; if (FILE* f = _wfopen(inFlag.c_str(), L"r")) { fgets(w, sizeof w, f); fclose(f); }
            if (!strncmp(w, "sketch", 6)) g_sketch = true;     // test: "sketch" in the file builds the sketch only
            if (!strncmp(w, "pad", 3)) g_padMode = 1; }        // test: "pad" - a levelled pad first
        DeleteFileW(inFlag.c_str());
        eng::DebugDumpTools();
        Log("instant test: supported %d, plan %d buildings %d roads %d drives %d paths", (int)eng::InstantSupported(), (int)g_plan.buildings.size(),
            (int)g_plan.roads.size(), (int)g_plan.drives.size(), (int)g_plan.paths.size());
        if (eng::InstantSupported() && g_area.ok) { if (g_padMode == 1 && PadLevel() > 0) g_padState = 1; else InstantStart(); }
    }
    PadTick();
    std::wstring abFlag = GameDir() + L"DistrictPlanner.autobuild";    // debug: place the selected game building on the first plan spots
    if (GetFileAttributesW(abFlag.c_str()) != INVALID_FILE_ATTRIBUTES) {
        DeleteFileW(abFlag.c_str());
        std::vector<V3> pos; std::vector<float> rot;
        for (size_t i = 0; i < g_plan.buildings.size() && pos.size() < 3; i += 4) {
            const Placed& b = g_plan.buildings[i];
            pos.push_back(LocalToWorld(g_area, b.ou, b.ov, 0));
            rot.push_back(g_buildRotSign * (atan2f(g_area.uz, g_area.ux) + b.rot * kPi / 2 + b.tilt));
        }
        Log("autobuild test: cursor active %d, type '%s', %d targets", (int)eng::CursorActive(), eng::CursorTypeName().c_str(), (int)pos.size());
        if (!pos.empty()) { ImVec2 d = PixelSize(); eng::StartAutoBuild(pos, rot, d.x, d.y); }
    }
    std::wstring flag = GameDir() + L"DistrictPlanner.selftest";
    if (GetFileAttributesW(flag.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    int stMode = 1, stHill = 0; { FILE* f = _wfopen(flag.c_str(), L"r"); if (f) { fscanf(f, "%d %d", &stMode, &stHill); fclose(f); } }   // "1 1": a hilly square (8..30 m of relief, the pad test)   // 2 = keep the services, 3 = also bigger (450 m, 2000 people)
    const float side = stMode == 7 ? 2000.0f : (stMode == 6 || stMode == 8) ? 700.0f : stMode == 3 ? 450.0f : 300.0f;   // 6 = big (700 m, 6000 people): kindergarten / school walking norms   // 7 = 2 km for 20 000 (a huge selection plans only the part needed)
    DeleteFileW(flag.c_str());
    g_selfTest = 2;
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    const float sx[6] = { 0.40f, 0.66f, 0.80f, 0.74f, 0.52f, 0.42f }, sy[6] = { 0.42f, 0.40f, 0.52f, 0.80f, 0.86f, 0.66f };
    std::vector<V3> pts;
    for (int i = 0; i < 6; ++i) { V3 p; if (eng::ScreenToTerrain(ds.x * sx[i], ds.y * sy[i], ds.x, ds.y, p)) pts.push_back(p); }
    Log("selftest: display %.0fx%.0f, points hit %d of 6", ds.x, ds.y, (int)pts.size());
    if (pts.size() < 6) return;
    {   // prefer a free, fairly flat 300 m square near the view: earlier test districts may still stand in front of the camera
        V3 c{ 0, 0, 0 }; for (auto& q : pts) { c.x += q.x / 6; c.z += q.z / 6; }
        bool found = false;
        std::vector<V3> linePts;      // roads, footpaths and trails already in the game: the test square keeps clear of them
        for (int mo : { 0xf7a0, 0xf968, 0xf7a8, 0xf908, 0xf8b0 }) {
            std::vector<std::vector<V3>> L; eng::ListNetLines(mo, L);
            for (auto& l : L) for (size_t k = 0; k < l.size(); ++k) {
                linePts.push_back(l[k]);
                if (k + 1 < l.size()) for (float t = 0.2f; t < 1; t += 0.2f) linePts.push_back({ l[k].x + (l[k + 1].x - l[k].x) * t, 0, l[k].z + (l[k + 1].z - l[k].z) * t });
            }
        }
        for (int ring = 0; ring < 45 && !found; ++ring)
            for (int a = -ring; a <= ring && !found; ++a) for (int b = -ring; b <= ring && !found; ++b) {
                if (std::max(abs(a), abs(b)) != ring) continue;
                float x0 = c.x + a * side / 2, z0 = c.z + b * side / 2, lo = 1e9f, hi = -1e9f; bool ok = true;
                for (float x = -20; x <= side + 20 && ok; x += 20) for (float z = -20; z <= side + 20 && ok; z += 20) {
                    if (eng::Occupied(x0 + x, z0 + z)) ok = false;
                    float h = eng::TerrainHeight(x0 + x, z0 + z); lo = std::min(lo, h); hi = std::max(hi, h);
                }
                for (auto& q : linePts) if (ok && q.x > x0 - 25 && q.x < x0 + side + 25 && q.z > z0 - 25 && q.z < z0 + side + 25) ok = false;
                if (fabsf(x0) > 7500 || fabsf(z0) > 7500 || fabsf(x0 + side) > 7500 || fabsf(z0 + side) > 7500) ok = false;   // z -8970 was past the map border (code 5)
                if (!ok || lo < 1 || (stHill ? hi - lo < 8 || hi - lo > 30 : hi - lo > 12)) continue;
                pts = { { x0, 0, z0 }, { x0 + side, 0, z0 }, { x0 + side, 0, z0 + side }, { x0, 0, z0 + side } };
                for (auto& q : pts) q.y = eng::TerrainHeight(q.x, q.z);
                Log("selftest: free square at %.0f %.0f (ring %d, height %.0f..%.0f)", x0, z0, ring, lo, hi);
                if (stMode == 5) {      // 5 = free-form outline like a brush one (40 corners) with a ring road and services
                    pts.clear();
                    for (int k = 0; k < 40; ++k) {
                        float an = k * 6.2832f / 40, rad = 125 + 14 * sinf(3 * an) + 7 * sinf(7 * an + 1);
                        V3 q{ x0 + side / 2 + cosf(an) * rad, 0, z0 + side / 2 + sinf(an) * rad }; q.y = eng::TerrainHeight(q.x, q.z); pts.push_back(q);
                    }
                }
                found = true;
            }
    }
    g_population = stMode == 7 ? 20000 : (stMode == 6 || stMode == 8) ? 6000 : stMode == 3 ? 2000 : 600; g_open = true; g_showLevel = false;
    { FILE* f = _wfopen((GameDir() + L"DistrictPlanner.walk").c_str(), L"r"); if (f) { fscanf(f, "%f", &g_walk); fclose(f); Log("selftest: walk radius %.0f m", g_walk); } }
    { FILE* f = _wfopen((GameDir() + L"DistrictPlanner.houseseed").c_str(), L"r"); char sb[32] = {};
      if (f) { fscanf(f, "%31s", sb); fclose(f); if (HouseSeedParse(sb)) { HouseSeedCompose(); Log("selftest: house seed %s", g_houseSeedText); } } }
    g_crossRoad = stMode == 3;
    {   // test district: only a building that is unlocked from the start, no services
        const auto& all = catalog::All();
        for (size_t i = 0; i < all.size(); ++i) g_houseSel[i] = stMode == 4 ? (all[i].id == "civ_dedina1a" || all[i].id == "civ_dedina1b") : all[i].id == "residental_brick_2";
        g_layout = stMode == 4 ? 1 : stMode == 8 ? 4 : 0;   // 4 = village test, 8 = perimeter blocks (700 m, 6000)
        g_ringRoad = stMode == 4 || stMode == 5;
        for (auto& sv : g_services) sv.enabled = stMode >= 2 && sv.typeIndex >= 0;
        for (int k = 0; k < 4; ++k) { g_utilBuild[k] = g_utilShow[k] = true; }
    }
    SetArea(pts);
}

#include "parks.inl"
// Only what the game's build menu offers (user, 2026-11-30: "a crooked big tennis court that is not in the menu"):
// once the game is up, types replaced by newer ones are marked, unticked and swapped out of the service rules.
void ApplyMenuFilter() {
    // the game fills tool +0x60 later than the menu loads (at start only 3 vehicle tools had it; playground_tenis got
    // it later in the session), so the check repeats every 10 s and re-applies when more types turn up.
    // playground_tenis is always out: it is not in the build menu (only playground_tenis2 is)
    static DWORD last = 0; static size_t seen = (size_t)-1;
    if (!eng::Ready() || GetTickCount() - last < 10000) return;
    last = GetTickCount();
    std::vector<std::string> rep; if (!eng::ReplacedTypes(rep)) return;
    rep.push_back("playground_tenis");
    if (rep.size() == seen) return;
    seen = rep.size();
    catalog::SetReplaced(rep);
    const auto& all = catalog::All();
    std::string names; int inCat = 0;
    for (auto& t : all) if (!t.inMenu) { ++inCat; if (names.size() < 600) names += " " + t.id; }
    for (size_t i = 0; i < all.size() && i < g_houseSel.size(); ++i) if (!all[i].inMenu) g_houseSel[i] = 0;
    g_houseOrder.clear();
    for (auto& s : g_services) {
        if (s.typeIndex < 0 || all[s.typeIndex].inMenu) continue;
        int best = -1; float area = 1e9f;
        for (size_t i = 0; i < all.size(); ++i) if (all[i].category == s.category && all[i].inMenu && all[i].sx * all[i].sz < area) { area = all[i].sx * all[i].sz; best = (int)i; }
        Log("menu filter: service '%s' %s -> %s", s.label, all[s.typeIndex].id.c_str(), best >= 0 ? all[best].id.c_str() : "none");
        s.typeIndex = best; if (best < 0) s.enabled = false;
    }
    std::string rn; for (auto& x : rep) rn += " " + x;
    Log("menu filter: %d tool records name a replacement:%s; %d catalog types not in the menu:%s", (int)rep.size(), rn.c_str(), inCat, names.c_str());
    g_dirty = true;
}
#include "zone.inl"
#include "demolish.inl"
#include "industry.inl"
#include "transport.inl"
#include "interchange.inl"
#include "presets.inl"
void SettingsPanel() {
    ImGui::SetNextWindowSize(ImVec2(440, 300), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(760, 110), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("##dp_settings", &g_setOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; } WrapText(); TitleVersion(false);
    ImGui::TextColored(ImVec4(0.57f, 0.18f, 0.15f, 1), "%s", T("Настройки"));
    ImGui::Separator();
    TabSettings();
    {   // achievements (user 2026-12-11): the game's own status and a way back after a change of game parameters
        static bool cleared = false;
        ImGui::Separator(); ImGui::TextColored(ImVec4(0.57f, 0.18f, 0.15f, 1), "%s", T("Достижения"));
        const int a = eng::AchievementFlags();
        if (a < 0) ImGui::TextWrapped("%s", T("Состояние достижений для этой версии игры неизвестно."));
        else if (!(a & 1)) ImGui::TextWrapped("%s", T("Достижения в этой игре недоступны (песочница или режим без ограничений) — мод это не меняет."));
        else {
            if (!(a & 6)) ImGui::TextWrapped("%s", T(cleared ? "Отметка снята. Сохраните игру." : "Достижения доступны."));
            if (a & 2) ImGui::TextWrapped("%s", T("Некоторые достижения недоступны: использованы коды игры (мод это не снимает)."));
            if (a & 4) {
                ImGui::TextWrapped("%s", T("Некоторые достижения недоступны: в этой игре меняли параметры."));
                if (ImGui::Button(T("Вернуть доступ к достижениям"))) cleared = eng::ClearSettingsChanged();
                ImGui::SetItemTooltip("%s", T("Снимает отметку игры «параметры изменены» в загруженной игре. Сохраните игру, иначе после загрузки старого сейва отметка вернётся."));
            }
        }
    }
    ImGui::End();
}

} // namespace

namespace ui {

float Scale(float screenHeight) {
    if (g_uiScalePct) return g_uiScalePct / 100.0f;
    return std::clamp(screenHeight / 1080.0f, 0.75f, 2.0f);
}

void ApplyStyle() {
    ImGui::StyleColorsLight();
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 7; st.FrameRounding = 4; st.GrabRounding = 4; st.TabRounding = 4; st.PopupRounding = 5; st.ChildRounding = 4;
    st.WindowBorderSize = 1.5f; st.FrameBorderSize = 1; st.WindowPadding = ImVec2(12, 10); st.ItemSpacing = ImVec2(8, 7);
    st.FramePadding = ImVec2(8, 5); st.ScrollbarSize = 16; st.CellPadding = ImVec2(6, 4);
    const ImVec4 paper(0.925f, 0.885f, 0.785f, 0.98f), light(0.975f, 0.95f, 0.875f, 1), ink(0.21f, 0.14f, 0.10f, 1);
    const ImVec4 brown(0.47f, 0.36f, 0.24f, 1), tan(0.84f, 0.76f, 0.61f, 1), tanHi(0.90f, 0.82f, 0.64f, 1), red(0.573f, 0.176f, 0.149f, 1);
    ImVec4* c = st.Colors;
    c[ImGuiCol_Text] = ink; c[ImGuiCol_TextDisabled] = ImVec4(0.47f, 0.40f, 0.32f, 1);
    c[ImGuiCol_WindowBg] = paper; c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0); c[ImGuiCol_PopupBg] = ImVec4(0.95f, 0.92f, 0.83f, 1);
    c[ImGuiCol_Border] = brown; c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = light; c[ImGuiCol_FrameBgHovered] = ImVec4(1, 0.98f, 0.91f, 1); c[ImGuiCol_FrameBgActive] = tanHi;
    c[ImGuiCol_Button] = tan; c[ImGuiCol_ButtonHovered] = tanHi; c[ImGuiCol_ButtonActive] = ImVec4(0.76f, 0.64f, 0.46f, 1);
    c[ImGuiCol_CheckMark] = red; c[ImGuiCol_SliderGrab] = red; c[ImGuiCol_SliderGrabActive] = ImVec4(0.70f, 0.22f, 0.18f, 1);
    c[ImGuiCol_Header] = ImVec4(0.84f, 0.76f, 0.61f, 0.7f); c[ImGuiCol_HeaderHovered] = tanHi; c[ImGuiCol_HeaderActive] = tan;
    c[ImGuiCol_Separator] = brown; c[ImGuiCol_SeparatorHovered] = red; c[ImGuiCol_SeparatorActive] = red;
    c[ImGuiCol_ResizeGrip] = ImVec4(0.47f, 0.36f, 0.24f, 0.4f); c[ImGuiCol_ResizeGripHovered] = brown; c[ImGuiCol_ResizeGripActive] = red;
    c[ImGuiCol_Tab] = tan; c[ImGuiCol_TabHovered] = tanHi; c[ImGuiCol_TabSelected] = light; c[ImGuiCol_TabSelectedOverline] = red;
    c[ImGuiCol_TabDimmed] = tan; c[ImGuiCol_TabDimmedSelected] = light;
    c[ImGuiCol_TableHeaderBg] = tan; c[ImGuiCol_TableBorderStrong] = brown; c[ImGuiCol_TableBorderLight] = ImVec4(0.47f, 0.36f, 0.24f, 0.45f);
    c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0); c[ImGuiCol_TableRowBgAlt] = ImVec4(0.47f, 0.36f, 0.24f, 0.08f);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0.47f, 0.36f, 0.24f, 0.12f); c[ImGuiCol_ScrollbarGrab] = ImVec4(0.62f, 0.50f, 0.36f, 1);
    c[ImGuiCol_ScrollbarGrabHovered] = brown; c[ImGuiCol_ScrollbarGrabActive] = red;
    c[ImGuiCol_TitleBg] = red; c[ImGuiCol_TitleBgActive] = red; c[ImGuiCol_TextSelectedBg] = ImVec4(0.573f, 0.176f, 0.149f, 0.3f);
    c[ImGuiCol_NavCursor] = red;
}

bool WantsGameMouse() { return g_pick || g_dragStop >= 0 || g_hoverStop >= 0 || g_infPick || g_trPick || g_icPick || g_icHover >= 0 || g_icDrag >= 0 || (g_tfPick && g_infOpen && g_trafficTab); }
// Esc: cancels a pick, else closes the mod window in front (user, 2026-11-30); returns whether Esc is the mod's now
static bool* EscFlag(const std::string& n) {
    if (n.find("dp_zone") != std::string::npos) return &g_zoneOpen;
    if (n.find("dp_parks") != std::string::npos) return &g_parkOpen;
    if (n.find("dp_industry") != std::string::npos) return &g_indOpen;
    if (n.find("dp_infra") != std::string::npos) return &g_infOpen;
    if (n.find("dp_transport") != std::string::npos) return &g_trOpen;
    if (n.find("dp_settings") != std::string::npos) return &g_setOpen;
    if (n.find("dp_panel") != std::string::npos) return &g_open;
    if (n.find("dp_icross") != std::string::npos) return &g_icOpen;
    if (n.find("dp_delete") != std::string::npos) return &g_delOpen;
    return nullptr;
}
// the mod window last in front (a click on the map takes the focus away, Esc should still close that card)
static std::vector<std::string> g_escOrder;
static bool EscOwner(std::string* front) {
    if (g_pick || g_infPick || g_trPick || g_icPick) return true;
    ImGuiContext& g = *GImGui;
    ImGuiWindow* w = g.NavWindow ? g.NavWindow->RootWindow : nullptr;
    if (w && EscFlag(w->Name)) {
        std::string n = w->Name; g_escOrder.erase(std::remove(g_escOrder.begin(), g_escOrder.end(), n), g_escOrder.end()); g_escOrder.push_back(n);
    }
    for (const char* n : { "##dp_panel3", "##dp_settings", "##dp_transport", "##dp_infra", "##dp_industry", "##dp_parks", "##dp_zone", "##dp_icross", "##dp_delete" })   // open but never in front
        if (*EscFlag(n) && std::none_of(g_escOrder.begin(), g_escOrder.end(), [&](const std::string& q) { return q.find(n + 2) != std::string::npos; })) g_escOrder.insert(g_escOrder.begin(), n);
    g_escOrder.erase(std::remove_if(g_escOrder.begin(), g_escOrder.end(), [](const std::string& q) { return !*EscFlag(q); }), g_escOrder.end());
    if (g_escOrder.empty()) return false;
    if (front) *front = g_escOrder.back();
    return true;
}
static void EscTick() {
    bool esc = eng::g_escHit.exchange(false);
    std::string front; eng::g_modWantsEsc = EscOwner(&front);
    if (esc && eng::g_modWantsEsc) {
        if (g_pick || g_infPick || g_trPick || g_icPick) { g_pick = g_pickZone = g_pickPark = g_pickInd = false; g_infPick = g_trPick = g_icPick = false; g_draft.clear(); g_brushCells.clear(); Log("esc: pick cancelled"); }
        else if (bool* f = EscFlag(front)) { *f = false; g_escOrder.pop_back(); Log("esc: closed %s", front.c_str()); ImGui::SetWindowFocus(nullptr); }
        eng::g_modWantsEsc = EscOwner(nullptr);
    }
}

void Draw() {
    DIAG_SCOPE("ui.Draw.body");
    if (!g_inited && !catalog::All().empty()) InitDefaults();
    if (ImGui::IsKeyPressed(ImGuiKey_F8, false)) g_open = !g_open;
    DIAG_GUARD("ui.esc", EscTick());
    {   // test: DistrictPlanner.picktest - the zone window with the polygon pick on (clicks must not reach the game)
        std::wstring pf = GameDir() + L"DistrictPlanner.picktest";
        if (GetFileAttributesW(pf.c_str()) != INVALID_FILE_ATTRIBUTES) { DeleteFileW(pf.c_str()); g_zoneOpen = true; g_pick = g_pickZone = true; g_pickPark = g_pickInd = false; g_drawTool = 1; g_draft.clear(); Log("picktest: zone polygon pick on"); }
    }
    ToggleButton();
    // buttons 58 px apart (54 + a 4 px gap: user, 2026-12-01 "twice closer")
    const float kStep = 58;
    ParkToggleButton(ImVec2(g_togglePos.x, g_togglePos.y + kStep));
    IndToggleButton(ImVec2(g_togglePos.x, g_togglePos.y + kStep * 2));
    ToolButton("##dp_inftoggle", ImVec2(g_togglePos.x, g_togglePos.y + kStep * 3), g_infOpen, T("Инфраструктура: дороги по точкам"), 0);
    ToolButton("##dp_trtoggle", ImVec2(g_togglePos.x, g_togglePos.y + kStep * 4), g_trOpen, T("Общественный транспорт: калькулятор"), 1);
    ToolButton("##dp_zonetoggle", ImVec2(g_togglePos.x, g_togglePos.y + kStep * 5), g_zoneOpen, T("Зона: что нужно, чтобы достроить, работники, выпуск"), 3);
    ToolButton("##dp_deltoggle", ImVec2(g_togglePos.x, g_togglePos.y + kStep * 6), g_delOpen, T("Удаление: снести всё в отмеченной зоне"), 4);
    ToolButton("##dp_settoggle", ImVec2(g_togglePos.x, g_togglePos.y + kStep * 7), g_setOpen, T("Настройки"), 2);

    if (!g_inited) return;
    if (!eng::Ready()) { g_pick = false; g_dragStop = g_hoverStop = -1; }
    SelfTest();
    {   // the game's achievement flags, logged when they change (user 2026-12-11: "achievements must work with the mod")
        static DWORD lastAch = 0; static int prevAch = -2;
        if (GetTickCount() - lastAch > 2000) { lastAch = GetTickCount(); const int a = eng::AchievementFlags();
            if (DeleteFileW((GameDir() + L"DistrictPlanner.achreset").c_str())) eng::ClearSettingsChanged();   // test: the settings button without the mouse
            if (a != prevAch) { Log("achievements: %s, cheats %s, settings changed %s (was %d)", a < 0 ? "unknown build" : (a & 1) ? "on" : "off", (a & 2) ? "yes" : "no", (a & 4) ? "yes" : "no", prevAch); prevAch = a; } }
    }
    {   // test helper: a file DistrictPlanner.hide closes the panel and its overlay (screenshots of the bare game)
        static DWORD lastHide = 0;
        if (GetTickCount() - lastHide > 1000) { lastHide = GetTickCount();
            if (DeleteFileW((GameDir() + L"DistrictPlanner.hide").c_str())) g_open = !g_open; }
    }
    if (g_parkOpen && !eng::ScriptActive()) ParkPanel();
    if (g_indOpen && !eng::ScriptActive()) IndPanel();
    UiTestTick(); ApplyMenuFilter(); InterchangeTick();
    if (g_infOpen && !eng::ScriptActive()) InfPanel(); else g_infPick = false;
    if (g_icOpen && !eng::ScriptActive()) IcWindow(); else g_icPick = false;
    if (g_trOpen && !eng::ScriptActive()) TrPanel(); else g_trPick = false;
    if (g_setOpen && !eng::ScriptActive()) SettingsPanel();
    if (g_zoneOpen && !eng::ScriptActive()) ZoneWindow();
    if (g_delOpen && !eng::ScriptActive()) DeleteWindow(); else if (!g_delOpen) g_pickDel = false;
    DeleteTick();
    ParkTick();
    IndTick();
    if (g_open && !eng::ScriptActive()) Panel();        // the line script needs the real mouse over the map
    if (g_dirty && g_planBuilt) g_dirty = false;      // the built plan stays on screen (see g_planBuilt)
    if (g_dirty && !g_planBusy && (eng::Ready() || !g_area.ok) && !ImGui::IsMouseDown(0) && !ImGui::IsAnyItemActive()) Regenerate();
    if (RegenPoll()) {
        {   // debug: DistrictPlanner.plandump -> the plan in plan_draw.py format (local u, v), DistrictPlanner.plan.txt
            std::wstring df = GameDir() + L"DistrictPlanner.plandump";
            if (GetFileAttributesW(df.c_str()) != INVALID_FILE_ATTRIBUTES) {
                FILE* f = _wfopen((GameDir() + L"DistrictPlanner.plan.txt").c_str(), L"w");
                if (f) {
                    float mu = 0, mv = 0;
                    for (auto& q : g_area.local) { mu = std::max(mu, q.u); mv = std::max(mv, q.v); }
                    fprintf(f, "A %g %g\n", mu, mv);
                    fprintf(f, "X %g %g %g %g %g %g\n", g_area.o.x, g_area.o.z, g_area.ux, g_area.uz, g_area.vx, g_area.vz);
                    const auto& all = catalog::All();
                    for (auto& b : g_plan.buildings) fprintf(f, "B %g %g %g %g %d %d %s %s\n", b.u, b.v, b.w, b.d, b.rot, b.net, all[b.type].category.c_str(), all[b.type].id.c_str());
                    for (size_t k = 0; k < g_plan.paths.size(); ++k) { auto& p = g_plan.paths[k]; fprintf(f, "P %g %g %g %g %d\n", p.u1, p.v1, p.u2, p.v2, k < g_plan.pathBuild.size() ? (int)g_plan.pathBuild[k] : 1); }
                    for (auto& p : g_plan.roads) fprintf(f, "R %g %g %g %g %g %d\n", p.u1, p.v1, p.u2, p.v2, p.width, (int)p.curve);
                    for (auto& p : g_plan.drives) fprintf(f, "D %g %g %g %g\n", p.u1, p.v1, p.u2, p.v2);
                    for (auto& p : g_plan.pedPts) fprintf(f, "E %g %g\n", p.u, p.v);
                    fclose(f);
                }
                Log("plan dump: %d buildings, %d roads, %d paths", (int)g_plan.buildings.size(), (int)g_plan.roads.size(), (int)g_plan.paths.size());
            }
        }
        // automatic stops: one more while houses are out of walking reach, all of them spread evenly along the main
        // street (each serves an equal stretch, not 2 houses on one and 20 on the other)
        // Once per plan change, not one stop per replan (user, 2026-11-29: "the timer keeps running and never stops" -
        // a 1-minute plan was redone up to 8 times, one stop more each time): the count the street needs at once
        // (a stop per walking radius), then again only while that still lowers the far houses. The planner sets its
        // own stops on a big selection (more stops in the plan than the player's): nothing to add then.
        static int prevFar = -1; static size_t prevStops = 0; static float prevSqm = -1;
        if (g_area.sqm != prevSqm) { prevSqm = g_area.sqm; prevFar = -1; }   // a new area: try again
        if (g_stops.size() == prevStops && prevFar >= 0 && g_plan.farHouses >= prevFar) prevFar = -2;   // the last one did not help
        if (g_plan.stops.size() > g_stops.size() + 1) prevFar = -2;
        if (g_autoStops && g_layout != 1 && g_area.ok && g_roadType > 0 && g_plan.farHouses > 0 && g_stops.size() < 8 && prevFar != -2) {   // the village layout spreads its own stops
            float L, R;
            if (PolyScan(g_area.local, g_roadV, L, R) && (R - L) / (g_stops.size() + 1) > 60) {
                size_t n = std::max(g_stops.size() + 1, std::min<size_t>(8, (size_t)ceilf((R - L) / std::max(100.0f, g_walk))));
                prevFar = g_plan.farHouses; prevStops = n;
                g_stops.clear();
                for (size_t k = 0; k < n; ++k) g_stops.push_back(L + (R - L) * (k + 0.5f) / n);
                g_dirty = true;
                Log("auto stops: %d houses too far, now %d stops", g_plan.farHouses, (int)n);
            }
        }
        if (g_selfTest == 2 && g_dragStop < 0)
            Log("plan: %.1f ha, houses %d, capacity %d, services %d, unplaced %d, steep skips %d, roads %.0f m, paths %.0f m, cut %.0f, fill %.0f, tooFar %d, stop walk %.0f m, unjoined %d",
                g_area.sqm / 10000.0f, g_plan.houses, g_plan.capacity, g_plan.services, g_plan.unplaced, g_plan.steepSkipped,
                g_plan.roadLength, g_plan.pathLength, g_plan.cut, g_plan.fill, g_plan.farHouses, g_plan.maxWalkToStop, g_plan.walkUnjoined);
    }
    if (eng::Ready()) {
        if (g_area.ok && g_open) { DrawWorld(); if (!g_pick) StopsInteraction(); }
        else g_hoverStop = g_dragStop = -1;
        if (g_parkOpen || g_parkRun || GetFileAttributesW((GameDir() + L"DistrictPlanner.planttest").c_str()) != INVALID_FILE_ATTRIBUTES) DrawPark();
        DrawZone(); DrawDelete();
        DrawIndustry();
        if (g_pick) Picking();
        InfPicking(); TrPicking(); TfPicking(); InfDraw(); TrDraw(); TfDraw(); IcDraw();
        StampTick();
        {   // test: DistrictPlanner.typetest - a window with a focused text field; what arrives in it goes to the log
            static bool on = false; static char buf[128] = ""; static std::string last;
            std::wstring tf = GameDir() + L"DistrictPlanner.typetest";
            if (!on && GetFileAttributesW(tf.c_str()) != INVALID_FILE_ATTRIBUTES) { DeleteFileW(tf.c_str()); on = true; buf[0] = 0; last.clear(); Log("typetest: field open"); }
            if (on) {
                ImGui::SetNextWindowPos(ImVec2(700, 300), ImGuiCond_Always);
                ImGui::Begin("##typetest", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar);
                ImGui::TextUnformatted("typetest");
                if (!ImGui::IsAnyItemActive()) ImGui::SetKeyboardFocusHere();
                ImGui::SetNextItemWidth(300);
                ImGui::InputText("##tt", buf, sizeof(buf));
                ImGui::End();
                if (last != buf) { last = buf; Log("typetest: '%s'", buf); }
                if (GetFileAttributesW((GameDir() + L"DistrictPlanner.typeoff").c_str()) != INVALID_FILE_ATTRIBUTES) { DeleteFileW((GameDir() + L"DistrictPlanner.typeoff").c_str()); on = false; }
            }
        }
    }
}

} // namespace ui

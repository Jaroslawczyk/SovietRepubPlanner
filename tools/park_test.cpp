// Offline check of the park generator: the real src/parks.inl with the game engine stubbed out (flat free ground,
// one street along the south edge, a water substation nearby). For every style writes build/park_<n>.txt for
// tools/park_draw.py and prints the counts. Build and run with tools/park_test.bat [seed number] [width height].
#include "../src/common.h"
#include "imgui.h"
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <algorithm>
#include <cmath>
using i18n::T;

std::wstring GameDir() { return L"F:\\steam\\steamapps\\common\\SovietRepublic\\"; }
std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}
void Log(const char* fmt, ...) { va_list a; va_start(a, fmt); vprintf(fmt, a); va_end(a); printf("\n"); }

static float g_W = 160, g_H = 110;
namespace eng {
    float TerrainHeight(float, float) { return 0; }
    int Occupied(float, float) { return 0; }
    bool Ready() { return true; }
    bool InstantBusy() { return false; }
    bool InstantSupported() { return true; }
    void QueueInstant(const std::vector<InstantJob>&) {}
    void InstantResults(std::vector<int>& c) { c.clear(); }
    std::vector<std::string> TreeTypes() { return {}; }
    void ListBuildings(std::vector<WorldBld>& out) { out = { { "water_substation", { g_W / 2, 0, -60 }, 0 } }; }
    void ListNetLines(int mgr, std::vector<std::vector<V3>>& out) {
        out.clear();
        if (mgr == 0xf7a0) out.push_back({ { -40, 0, -12 }, { g_W + 40, 0, -12 } });     // a street 12 m south of the park
    }
}

namespace {
const float kPi = 3.14159265f;
struct Area {
    bool ok = false;
    std::vector<V3> pts;
    V3 o{}; float ux = 1, uz = 0, vx = 0, vz = 1;
    std::vector<V2> local;
    float minU = 0, maxU = 0, minV = 0, maxV = 0, sqm = 0;
} g_area;
PlanResult g_plan;
bool g_pick = false, g_pickPark = false; int g_drawTool = 0; float g_brushR = 30;
std::vector<std::pair<int, int>> g_brushCells; std::vector<V3> g_draft;
float g_buildRotSign = -1.0f;
V3 LocalToWorld(const Area& a, float u, float v, float lift = 0.3f) { return { a.o.x + a.ux * u + a.vx * v, lift, a.o.z + a.uz * u + a.vz * v }; }
V2 WorldToLocal(const Area& a, const V3& p) { float dx = p.x - a.o.x, dz = p.z - a.o.z; return { dx * a.ux + dz * a.uz, dx * a.vx + dz * a.vz }; }
std::vector<V3> Sample(const Area& a, float u1, float v1, float u2, float v2, float = 10.0f) { return { LocalToWorld(a, u1, v1), LocalToWorld(a, u2, v2) }; }
bool Proj(const V3&, ImVec2&) { return false; }
void DrawPolyline(ImDrawList*, const std::vector<V3>&, ImU32, float) {}
bool ViewCentre(V3& out) { out = { 0, 0, 0 }; return false; }
void FinishBrush() {}
void* Icon(const std::string&) { return nullptr; }
void ButtonGameIcon(ImDrawList*, ImVec2, float, const char*, bool, ImU32) {}
bool SeedRow(const char*, char*, int, void (*)(), bool (*)(const char*), unsigned&) { return false; }
#include "../build/noded.inl"
#include "../src/parks.inl"
}

int main(int argc, char** argv) {
    catalog::Load();
    if (getenv("RAILDUMP")) {                  // buildings with rail connections: category and the connection points
        for (auto& b : catalog::All()) if (!b.railConns.empty()) {
            printf("%s [%s]:", b.id.c_str(), b.category.c_str());
            for (auto& c : b.railConns) printf(" (%.1f %.1f)", c.x, c.z);
            printf("\n");
        }
        return 0;
    }
    for (auto id : { "co_ferris_wheel", "fountain1", "fountain2", "fountain3", "monument_statue_big", "monument_star", "playground_football", "playground_tenis", "warehouse_open", "storage_rumble_small", "garage_small" }) {
        int t = ParkType(id); if (t >= 0) printf("size %s %.0f x %.0f\n", id, catalog::All()[t].sx, catalog::All()[t].sz);
    }
    unsigned seed = argc > 1 ? (unsigned)atoi(argv[1]) : 1;
    if (argc > 3) { g_W = (float)atof(argv[2]); g_H = (float)atof(argv[3]); }
    for (int s = 0; s < kParkStyleN; ++s) {
        g_parkStyle = s; g_parkStep = kParkStyles[s].step; g_parkSeed = seed; g_parkDensity = 50; g_parkDecor = 50;
        SetParkArea({ { 0, 0, 0 }, { g_W, 0, 0 }, { g_W, 0, g_H }, { 0, 0, g_H } });
        const Park& p = g_park;
        std::vector<PathSeg> segs = p.paths; segs.insert(segs.end(), p.links.begin(), p.links.end());
        int pieces = 0, shortP = 0;
        int all0 = 0; for (auto& q : Noded(segs)) { ++all0; if (hypotf(q.first.u2 - q.first.u1, q.first.v2 - q.first.v1) < 5) ++shortP; }
        pieces = (int)ParkPieces(segs).size();
        char fn[64]; snprintf(fn, sizeof(fn), "park_%d.txt", s + 1);
        FILE* f = fopen(fn, "w");
        fprintf(f, "S %s %.0f %.0f %s\n", g_parkSeedText, g_W, g_H, kParkStyles[s].name);
        for (auto& q : p.paths) fprintf(f, "P %.2f %.2f %.2f %.2f\n", q.u1, q.v1, q.u2, q.v2);
        for (auto& q : p.links) fprintf(f, "L %.2f %.2f %.2f %.2f\n", q.u1, q.v1, q.u2, q.v2);
        for (auto& it : p.items) fprintf(f, "I %s %.2f %.2f %.2f %.2f\n", catalog::All()[it.type].id.c_str(), it.u, it.v, it.w, it.d);
        for (auto& t : p.trees) fprintf(f, "T %.2f %.2f %d\n", t.first.u, t.first.v, t.second);
        fclose(f);
        printf("  -> %s: %d footpath pieces to build (%d short pieces merged)\n", g_parkSeedText, pieces, shortP);
    }
    return 0;
}

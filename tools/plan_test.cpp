// Offline check of the planner: builds a plan for a rectangle with the game's own building catalogue and writes it
// as plain text for tools/plan_draw.py. Build and run with tools/plan_test.bat.
#include "../src/common.h"
#include <cstdio>
#include <cstdarg>
#include <cstring>

std::wstring GameDir() { return L"F:\\steam\\steamapps\\common\\SovietRepublic\\"; }
std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}
void Log(const char* fmt, ...) { static DWORD t0 = GetTickCount(); printf("[%6lu] ", GetTickCount() - t0); va_list a; va_start(a, fmt); vprintf(fmt, a); va_end(a); printf("\n"); }

static int Find(const char* id) {
    const auto& all = catalog::All();
    for (size_t i = 0; i < all.size(); ++i) if (all[i].id == id) return (int)i;
    return -1;
}
int main(int argc, char** argv) {
    catalog::Load();
    if (getenv("RESLIST")) {        // debug: residential types - id, name, size, capacity, footpath entrances
        catalog::SetEnglish(true);
        for (auto& t : catalog::All()) if (t.category == "LIVING") {
            int ped = 0; for (auto& c : t.conns) if (c.kind == 0) ++ped;
            printf("%s | %s | %.0f x %.0f | %d | ped %d\n", t.id.c_str(), t.name.c_str(), t.sx, t.sz, t.capacity, ped);
        }
        return 0;
    }
    if (const char* q = getenv("TEXTSEARCH")) {      // debug: game text ids whose English text contains q
        catalog::SetEnglish(true);
        for (int id = 0; id < 40000; ++id) { std::string t = catalog::GameText(id); if (!t.empty() && t.find(q) != std::string::npos) printf("text %d: %s\n", id, t.c_str()); }
        return 0;
    }
    float W = argc > 1 ? (float)atof(argv[1]) : 500, H = argc > 2 ? (float)atof(argv[2]) : 480;
    PlanInput in;
    in.poly = { { 0, 0 }, { W, 0 }, { W, H }, { 0, H } };
    if (const char* ps = getenv("POLY")) {           // any outline: POLY="u,v;u,v;..." (irregular district test)
        in.poly.clear(); float u, v; int n = 0;
        while (sscanf(ps, "%f,%f%n", &u, &v, &n) == 2) { in.poly.push_back({ u, v }); ps += n; if (*ps == ';') ++ps; else break; }
        W = 0; H = 0; for (auto& p : in.poly) { W = std::max(W, p.u); H = std::max(H, p.v); }
    }
    in.population = argc > 3 ? atoi(argv[3]) : 9500;
    in.fillAll = true;
    if (getenv("LAYOUT")) in.layout = atoi(getenv("LAYOUT"));
    if (getenv("SEED")) in.seed = (unsigned)atoi(getenv("SEED"));
    if (getenv("POP")) in.fillAll = false;
    if (getenv("RING")) in.ringRoad = true;
    if (getenv("RINGX")) in.ringCorners = 1;
    if (getenv("AUTOSTOPS")) { in.autoStops = true; in.stopsU.clear(); in.stopType = Find("busstop"); }
    in.gap = 1.45f; in.band = 4.85f;
    in.houseTypes = { Find("residental_brick_2") };
    if (argc > 4) { in.houseTypes.clear(); for (int k = 4; k < argc; ++k) in.houseTypes.push_back(Find(argv[k])); }
    static std::vector<ServiceRule> svc = {
        { "SHOP", "shop", true, 2000, Find("shop_prior") }, { "KINDERGARTEN", "kg", true, 2500, Find("kindergarten") },
        { "SCHOOL", "school", true, 3000, Find("school") }, { "GAS_STATION", "gas", true, 3000, Find("gas_station") }, { "HOSPITAL", "hosp", true, 3000, Find("hospital") }, { "KINO", "kino", true, 5000, Find("kino"), "kino", 0.10f, "kino,kino_druzba" } };
    in.services = &svc;
    in.roadType = 1; in.roadV = H / 2; in.stopsU = { W / 2 + 40 }; in.stopType = Find("busstop_big");
    if (in.stopType < 0) in.stopType = Find("bus_stop");
    if (in.stopType < 0) in.stopType = Find("busstop");
    in.streetSpacing = getenv("STREET") ? (float)atof(getenv("STREET")) : 220;
    if (getenv("PERIM")) { in.perimeter = true; for (size_t i = 0; i < catalog::All().size(); ++i) if (catalog::All()[i].lshape && catalog::All()[i].category == "LIVING") { in.cornerType = (int)i; break; } }
    in.stopsAllStreets = in.layout == 1;   // as the panel does
    if (getenv("COURT")) in.courtyards = true;
    if (getenv("MIRROR")) in.houseMirror = true;
    if (getenv("TILT")) in.houseTilt = (float)atof(getenv("TILT"));
    if (getenv("WALK"))in.walkRadius = (float)atof(getenv("WALK"));
    for (int k = 0; k < 4; ++k) in.utilBuild[k] = true;
    if (getenv("AUTOSTOPS")) { in.autoStops = true; in.stopsU.clear(); in.stopType = Find("busstop"); }
    PlanResult r = MakePlan(in);
    FILE* f = fopen("plan.txt", "w");
    fprintf(f, "A %g %g\n", W, H);
    for (auto& q : in.poly) fprintf(f, "O %g %g\n", q.u, q.v);
    const auto& all = catalog::All();
    for (auto& b : r.buildings) fprintf(f, "B %g %g %g %g %d %d %s\n", b.u, b.v, b.w, b.d, b.rot, b.net, all[b.type].category.c_str());
    for (size_t k = 0; k < r.paths.size(); ++k) { auto& p = r.paths[k]; fprintf(f, "P %g %g %g %g %d\n", p.u1, p.v1, p.u2, p.v2, k < r.pathBuild.size() ? (int)r.pathBuild[k] : 1); }
    for (auto& p : r.roads) fprintf(f, "R %g %g %g %g %g\n", p.u1, p.v1, p.u2, p.v2, p.width);
    for (auto& p : r.drives) fprintf(f, "D %g %g %g %g\n", p.u1, p.v1, p.u2, p.v2);
    for (auto& p : r.utilLines) fprintf(f, "U %g %g %g %g %d\n", p.u1, p.v1, p.u2, p.v2, p.net);
    for (auto& p : r.pedPts) fprintf(f, "E %g %g\n", p.u, p.v);
    fclose(f);
    printf("houses %d capacity %d services %d unplaced %d noPath %d noRoad %d cutOff %d uncovered %d %d %d %d\n", r.houses, r.capacity, r.services, r.unplaced,
           r.noPath, r.noRoad, r.cutOff, r.utilUncovered[0], r.utilUncovered[1], r.utilUncovered[2], r.utilUncovered[3]);
    printf("straight links %d, missed %d, stops %d, far houses %d, walk to stop %.0f m, unjoined %d, norms %.0f %.0f %.0f far %d %d %d\n", r.straightLinks, r.straightMiss, (int)r.stops.size(), r.farHouses,
           r.maxWalkToStop, r.walkUnjoined, r.normWalk[0], r.normWalk[1], r.normWalk[2], r.normFar[0], r.normFar[1], r.normFar[2]);
    for (auto& s : r.stops) printf("stop %.0f %.0f\n", s.u, s.v);
    if (getenv("FARDUMP")) for (auto& b : r.buildings) if (b.tooFar) printf("far %.0f %.0f\n", b.u, b.v);
    printf("norm walk shop %.0f (%d far) kg %.0f (%d far) school %.0f (%d far)\n", r.normWalk[0], r.normFar[0], r.normWalk[1], r.normFar[1], r.normWalk[2], r.normFar[2]);
    return 0;
}

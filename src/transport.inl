// Public transport calculator (user, 2026-11-28): points of a route (A ... B, stops between), passengers a day one
// way -> which kind of transport suits it and how many of which vehicles the game sells. Vehicle data and pictures
// come from the game's own files: media_soviet/{vehicles,trains,helicopters,airplanes}/<id>/script.ini + preview.dds
// (also dlc*/vehicles). Included into ui.cpp after industry.inl.

struct TrVeh {
    std::string id, name; int kind = 0;           // 0 bus, 1 tram, 2 metro, 3 passenger train (wagon), 4 helicopter, 5 airplane
    int cap = 0; float speed = 0, cost = 0; int y1 = 0, y2 = 9999; std::wstring preview; void* tex = nullptr; bool texTried = false;
};
static std::vector<TrVeh> g_trVeh; static std::vector<TrVeh> g_trLocos;   // locomotives for passenger trains (no seats)
static bool g_trOpen = false, g_trPick = false;
static std::vector<V3> g_trPts;
static int g_trPerDay = 2000, g_trYear = 1980, g_trPeakPct = 15; static float g_trKm = 0; static bool g_trOnlyNow = true;
static const char* TrKindName(int k) {
    static const char* ru[] = { "Автобус", "Трамвай", "Метро", "Поезд", "Вертолёт", "Самолёт" };
    return T(ru[std::clamp(k, 0, 5)]);
}

static void TrLoad() {
    if (!g_trVeh.empty() || !g_trLocos.empty()) return;
    std::wstring media = GameDir() + L"media_soviet\\";
    std::vector<std::wstring> dirs = { L"vehicles", L"trains", L"helicopters", L"airplanes" };
    for (int d = 2; d <= 5; ++d) dirs.push_back(L"dlc" + std::to_wstring(d) + L"\\vehicles");
    std::map<std::string, int> wagonCap;              // trainset wagons of trams / metro
    struct Raw { TrVeh v; std::string type, set; bool tram = false, metro = false, loco = false, pass = false; };
    std::vector<Raw> raws;
    for (auto& dname : dirs) {
        std::wstring base = media + dname + L"\\";
        WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((base + L"*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
            std::wstring folder = base + fd.cFileName + L"\\";
            FILE* f = _wfopen((folder + L"script.ini").c_str(), L"rb");
            if (!f) continue;
            Raw r; r.v.id = WideToUtf8(fd.cFileName); r.v.preview = folder + L"preview.dds";
            char line[512]; int nameId = -1; std::string nameStr;
            while (fgets(line, sizeof(line), f)) {
                char key[96] = ""; if (sscanf(line, " $%95s", key) != 1) continue;
                const char* rest = line + strcspn(line, " \t") ; while (*rest == ' ' || *rest == '\t') ++rest;
                std::string k = key;
                if (k == "TYPE") r.type = rest;
                else if (k == "NAME") nameId = atoi(rest);
                else if (k == "NAME_STR") { nameStr = rest; while (!nameStr.empty() && (nameStr.back() == '\n' || nameStr.back() == '\r')) nameStr.pop_back(); }
                else if (k == "MOVEMENT_SPEED") r.v.speed = (float)atof(rest);
                else if (k == "RESOURCE_CAPACITY") r.v.cap = atoi(rest);
                else if (k == "RESOURCE_TRANSPORT_TYPE") r.pass = strstr(rest, "PASSANGER") != nullptr;
                else if (k == "COST_RUB" || k == "COST_USD") r.v.cost = (float)atof(rest);
                else if (k == "AVAILABLE") { int a = 0, b = 9999; if (sscanf(rest, "%d %d", &a, &b) >= 1) { r.v.y1 = a; r.v.y2 = b; } }
                else if (k == "TRAINGROUP_TRAM") r.tram = true;
                else if (k == "TRAINGROUP_METRO") r.metro = true;
                else if (k == "TRAINGROUP_LOCOMOTIVE") r.loco = true;
                else if (k == "TRAINSET") { char s2[96] = ""; sscanf(rest, "%95s", s2); r.set = s2; }
                else if (k == "PURCHASE_EXCLUDE") r.type = "";
            }
            fclose(f);
            r.v.name = nameId >= 0 ? catalog::GameText(nameId) : "";
            if (r.v.name.empty()) r.v.name = !nameStr.empty() ? nameStr : r.v.id;
            raws.push_back(r);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    for (auto& r : raws) if (r.type.find("RAIL_VAGON") != std::string::npos && r.pass) wagonCap[r.v.id] = r.v.cap;
    for (auto& r : raws) {
        TrVeh v = r.v;
        if (r.type.find("VEHICLETYPE_ROAD") != std::string::npos) { if (!r.pass || v.cap < 10) continue; v.kind = 0; }   // buses (not cars)
        else if (r.type.find("HELICOPTER") != std::string::npos) { if (!r.pass) continue; v.kind = 4; }
        else if (r.type.find("AIRPLANE") != std::string::npos) { if (!r.pass) continue; v.kind = 5; }
        else if (r.type.find("RAIL_LOCOMOTIVE") != std::string::npos) {
            if (r.tram || r.metro) {
                v.kind = r.tram ? 1 : 2;
                auto it = wagonCap.find(r.set); if (it != wagonCap.end() && r.set != v.id) v.cap += it->second;   // the set's wagon
                if (v.cap <= 0) continue;
            } else if (r.loco) { g_trLocos.push_back(v); continue; }
            else continue;
        }
        else if (r.type.find("RAIL_VAGON") != std::string::npos) {
            if (!r.pass || v.cap <= 0) continue;
            bool setPart = false; for (auto& q : raws) if (q.set == v.id && (q.tram || q.metro)) setPart = true;
            if (setPart) continue;                    // the second car of a tram / metro set
            v.kind = 3;
        }
        else continue;
        g_trVeh.push_back(v);
    }
    Log("transport: %d passenger vehicles, %d locomotives read from the game files", (int)g_trVeh.size(), (int)g_trLocos.size());
}

// A loaded DDS (DXT1/3/5) or PNG picture of a vehicle, the first time it is drawn.

static void* TrTex(TrVeh& v) { if (!v.texTried) { v.texTried = true; v.tex = LoadDdsTexture(v.preview); } return v.tex; }

struct TrResult { int veh; int count; int wagons; float interval, roundMin, perHour; float score; };
static float TrKm() {
    if (g_trPts.size() >= 2) { float s = 0; for (size_t i = 1; i < g_trPts.size(); ++i) s += hypotf(g_trPts[i].x - g_trPts[i - 1].x, g_trPts[i].z - g_trPts[i - 1].z); return s / 1000.0f; }
    return g_trKm;
}
// How well a kind suits a route of L km with P passengers an hour one way (1 = made for it, 0 = no).
static float TrSuit(int kind, float L, float P) {
    switch (kind) {
    case 0: return (L <= 25 ? 1.0f : 25 / L) * (P <= 1500 ? 1.0f : 1500 / P);
    case 1: return (L <= 15 ? 1.0f : 15 / L) * (P >= 600 ? 1.0f : P / 600) * (P <= 7000 ? 1.0f : 7000 / P);
    case 2: return (L <= 30 ? 1.0f : 30 / L) * (P >= 4000 ? 1.0f : P / 4000);
    case 3: return (L >= 8 ? 1.0f : L / 8) * (P >= 300 ? 1.0f : P / 300);
    case 4: return (L >= 10 ? 1.0f : L / 10) * (P <= 150 ? 1.0f : 150 / P);
    default: return (L >= 150 ? 1.0f : L / 150) * (P <= 600 ? 1.0f : 600 / P);
    }
}
static std::vector<TrResult> TrCompute() {
    std::vector<TrResult> out;
    float L = TrKm(), P = g_trPerDay * g_trPeakPct / 100.0f;
    if (L <= 0.05f || P <= 0) return out;
    int stops = std::max(0, (int)g_trPts.size() - 2);
    float bestLoco = 0; for (auto& l : g_trLocos) if (!g_trOnlyNow || (g_trYear >= l.y1 && g_trYear <= l.y2)) bestLoco = std::max(bestLoco, l.speed);
    for (size_t i = 0; i < g_trVeh.size(); ++i) {
        const TrVeh& v = g_trVeh[i];
        if (g_trOnlyNow && (g_trYear < v.y1 || g_trYear > v.y2)) continue;
        float speed = v.speed, eff = v.kind <= 1 ? 0.55f : v.kind == 2 ? 0.7f : v.kind == 3 ? 0.75f : 0.85f;
        int wagons = 1, cap = v.cap;
        if (v.kind == 3) { if (bestLoco <= 0) continue; speed = std::min(speed > 0 ? speed : bestLoco, bestLoco); }
        float dwell = v.kind >= 4 ? 15.0f : v.kind == 3 ? 2.0f : 0.5f;            // minutes per stop
        float roundMin = 2 * L / std::max(5.0f, speed * eff) * 60 + 2 * stops * dwell + 2 * (v.kind >= 4 ? 20.0f : 5.0f);
        if (v.kind == 3) {                                                        // as many wagons as the flow needs, 3..10
            wagons = std::clamp((int)ceilf(P * roundMin / 60.0f / std::max(1, v.cap) / 2.0f), 3, 10); cap = v.cap * wagons;
        }
        float perVehHour = 60.0f / roundMin * cap;
        int count = std::max(1, (int)ceilf(P / perVehHour));
        TrResult r{ (int)i, count, wagons, roundMin / count, roundMin, perVehHour, 0 };
        float suit = TrSuit(v.kind, L, P);
        r.score = suit * 100 - count * 0.8f - (r.interval > 30 ? (r.interval - 30) * 0.5f : 0) + speed * 0.02f;
        out.push_back(r);
    }
    std::sort(out.begin(), out.end(), [](const TrResult& a, const TrResult& b) { return a.score > b.score; });
    return out;
}

void TrPicking() {
    if (!g_trPick) return;
    ImGuiIO& io = ImGui::GetIO();
    V3 hit; bool ok = !io.WantCaptureMouse && eng::ScreenToTerrain(io.MousePos.x, io.MousePos.y, io.DisplaySize.x, io.DisplaySize.y, hit);
    if (ImGui::IsMouseClicked(1)) { g_trPick = false; return; }
    if (ok && ImGui::IsMouseClicked(0) && g_trPts.size() < 32) g_trPts.push_back(hit);
}
void TrDraw() {
    if (!g_trOpen || g_trPts.empty()) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    std::vector<V3> line;
    for (size_t i = 0; i < g_trPts.size(); ++i) {
        if (i) for (int k = 1; k <= 20; ++k) { V3 a = g_trPts[i - 1], b = g_trPts[i]; V3 w{ a.x + (b.x - a.x) * k / 20, 0, a.z + (b.z - a.z) * k / 20 }; w.y = eng::TerrainHeight(w.x, w.z) + 1; line.push_back(w); }
        else { V3 w = g_trPts[0]; w.y += 1; line.push_back(w); }
    }
    DrawPolyline(dl, line, IM_COL32(60, 120, 230, 230), 3.0f);
    for (size_t i = 0; i < g_trPts.size(); ++i) {
        ImVec2 sp; if (!Proj(g_trPts[i], sp)) continue;
        dl->AddCircleFilled(sp, 7, IM_COL32(60, 120, 230, 255));
        char t[8]; snprintf(t, sizeof(t), "%c", i == 0 ? 'A' : i + 1 == g_trPts.size() ? 'B' : (char)('0' + std::min<size_t>(i, 9)));
        dl->AddText(ImVec2(sp.x - 4, sp.y - 7), IM_COL32(255, 255, 255, 255), t);
    }
}

void TrPanel() {
    TrLoad();
    ImGui::SetNextWindowSize(ImVec2(560, 600), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(760, 110), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("##dp_transport", &g_trOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    ImGui::TextColored(ImVec4(0.57f, 0.18f, 0.15f, 1), "%s", T("Общественный транспорт: калькулятор"));
    ImGui::Separator();
    if (ImGui::Button(g_trPick ? T("Готово (ПКМ)") : T("Точки на карте"))) g_trPick = !g_trPick;
    ImGui::SameLine(); if (ImGui::Button(T("Очистить"))) g_trPts.clear();
    ImGui::SameLine(); ImGui::TextDisabled("%s", T("A, остановки, B — щелчками по земле"));
    if (g_trPts.size() < 2) { ImGui::SetNextItemWidth(120); ImGui::InputFloat(T("Длина маршрута, км"), &g_trKm, 0.5f, 5.0f, "%.1f"); }
    else ImGui::Text(T("Длина маршрута: %.1f км, остановок между A и B: %d"), TrKm(), (int)g_trPts.size() - 2);
    ImGui::SetNextItemWidth(120); ImGui::InputInt(T("Пассажиров в день в одну сторону"), &g_trPerDay, 100, 1000); g_trPerDay = std::max(0, g_trPerDay);
    ImGui::SetNextItemWidth(120); ImGui::SliderInt(T("Доля часа пик, %"), &g_trPeakPct, 5, 40);
    ImGui::SetNextItemWidth(120); ImGui::InputInt(T("Год"), &g_trYear, 1, 10); ImGui::SameLine(); ImGui::Checkbox(T("только доступные в этом году"), &g_trOnlyNow);
    auto res = TrCompute();
    ImGui::Separator();
    if (res.empty()) { ImGui::TextDisabled("%s", T("Задайте маршрут и число пассажиров.")); ImGui::End(); return; }
    // the best kind first, then up to 3 models of each of the 3 best kinds
    std::vector<int> kinds; for (auto& r : res) { int k = g_trVeh[r.veh].kind; if (std::find(kinds.begin(), kinds.end(), k) == kinds.end()) kinds.push_back(k); }
    ImGui::Text(T("Лучше всего подходит: %s"), TrKindName(kinds[0]));
    ImGui::BeginChild("##trres", ImVec2(0, 0));
    for (size_t ki = 0; ki < kinds.size() && ki < 3; ++ki) {
        ImGui::SeparatorText(TrKindName(kinds[ki]));
        int shown = 0;
        for (auto& r : res) {
            TrVeh& v = g_trVeh[r.veh];
            if (v.kind != kinds[ki] || shown >= 3) continue;
            ++shown;
            ImGui::PushID(r.veh);
            if (void* t = TrTex(v)) { ImGui::Image((ImTextureID)t, ImVec2(96, 48)); ImGui::SameLine(); }
            ImGui::BeginGroup();
            ImGui::Text("%s  (%d-%d)", v.name.c_str(), v.y1, v.y2);
            if (v.kind == 3) ImGui::Text(T("%d поездов по %d вагонов (%d мест), интервал %.0f мин"), r.count, r.wagons, v.cap * r.wagons, r.interval);
            else ImGui::Text(T("%d шт. по %d мест, интервал %.0f мин"), r.count, v.cap, r.interval);
            ImGui::TextDisabled(T("круг %.0f мин, %.0f пасс./ч на машину, скорость %.0f км/ч"), r.roundMin, r.perHour, v.speed);
            ImGui::EndGroup();
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::End();
}

// ---- Infrastructure: points on the map -> a road routed over the terrain (user, 2026-11-28: "roads between given
// points, regenerate, all road types, levelling, 4 standards: balance / economy / shortest / adapted to the landscape").
// A* over a 10 m grid round the points (16 directions, so lines are not stuck to 45 degrees): cost = length x (1 + grade
// penalty) + turn penalty, buildings blocked, game roads crossable at a price, a seeded noise for "another variant".
// The cell path is then straightened into pieces of 10..60 m that stay on the found corridor, and given a height
// profile: where the ground is steeper than the mode allows, the low points are raised (embankment, a bridge when
// high - the game decides from the road's height over the ground). Cuts and tunnels are not done.
static bool g_infOpen = false, g_infPick = false; static std::vector<V3> g_infPts; static std::string g_infNote;
static int g_infMode = 0; static unsigned g_infSeed = 1;
// Road and bridge kinds as the game's own tools call the road manager (recorded 2026-11-28 by selecting each tool and
// drawing a piece: PATH start r8 = sub, update type): name of the tool (its icon is media_soviet/editor/tool_<tool>.png),
// type, sub. Bridges are type 10 with the bridge kind in sub; the game sets the deck height itself, one piece from bank
// to bank (550 m pieces were taken).
struct InfKind { const char* tool; const char* name; int type, sub; };
static const InfKind kInfRoads[] = {
    { "road_mud", "грунтовая", -1, 0 }, { "road_gravel", "гравийная", 0, 0 }, { "road_asphalt", "асфальт", 1, 0 },
    { "road_asphaltside", "асфальт с тротуарами", 2, 0 }, { "road_panel", "панельная", 1, 1 }, { "road_brick", "брусчатка", 1, 2 },
    { "road_brickside", "брусчатка с тротуарами", 2, 1 }, { "road_onelane", "однополосная", 8, 0 },
    { "road_asphalttram", "асфальт с трамваем", 4, 0 }, { "road_paneltram", "панельная с трамваем", 4, 1 }, { "road_bricktram", "брусчатка с трамваем", 4, 2 },
    { "road_asphalttroley", "асфальт с троллейбусом", 3, 0 }, { "road_bricktroley", "брусчатка с троллейбусом", 3, 1 },
};
static const InfKind kInfBridgeKinds[] = {
    { "road_bridge", "мост стальной", 10, 0 }, { "road_bridge_wood", "мост деревянный", 10, 1 }, { "road_bridge_prefab", "мост сборный", 10, 2 },
    { "road_bridge_concrete", "мост бетонный", 10, 3 }, { "road_bridge_stone", "мост каменный", 10, 4 }, { "road_bridge_new1", "мост новый 1", 10, 5 },
    { "road_bridge_new2", "мост новый 2", 10, 6 }, { "road_bridge_new3", "мост новый 3", 10, 7 }, { "road_bridge_new4", "мост новый 4", 10, 8 },
};
static int g_infKind = 2, g_infBridgeKind = 3;
static bool g_infBridgeOn = true;            // bridges over water: the game refused raised road pieces with every bridge
                                             // tool tried (road_bridge, _concrete, _wood; sub 0/1) - test switch only
struct InfPiece { V3 a, b; float ha, hb; bool bridge = false; };
static std::vector<InfPiece> g_infRoute; static float g_infLen = 0, g_infMaxGrade = 0; static int g_infRaised = 0, g_infBridges = 0;
// Water (without bridges the route goes round it): the game has one water level for the whole map at height 0 (measured across a river: banks 3.8 m, bed -6 m,
// the shore line at 0..0.3 m); ground under 0.5 m is water, crossed by a bridge piece from bank to bank.
const float kInfWater = 0.5f;
struct InfModeDef { const char* name; const char* tip; float maxGrade, slopeW, turnW, roadW, noise, waterW; };
static const InfModeDef kInfModes[] = {
    { "баланс", "Уклон до 8 %, умеренные повороты, мосты там, где обход намного длиннее.", 0.08f, 25, 4, 1.5f, 0.10f, 6 },
    { "экономия", "Меньше насыпей и мостов: держится рельефа, уклон до 10 %, обходит воду, даже если дорога выходит длиннее.", 0.10f, 60, 2, 1.2f, 0.08f, 25 },
    { "кратчайший", "Почти прямо: уклон до 15 %, мосты через воду без обходов, обходы только вокруг зданий.", 0.15f, 4, 1, 1.0f, 0.04f, 1.5f },
    { "по ландшафту", "Уклон до 5 %, вдоль склонов и серпантином, плавные изгибы — для гор и живописных дорог.", 0.05f, 120, 0.5f, 2.0f, 0.15f, 10 },
};
void InfPicking() {
    if (!g_infPick) return;
    ImGuiIO& io = ImGui::GetIO();
    V3 hit; bool ok = !io.WantCaptureMouse && eng::ScreenToTerrain(io.MousePos.x, io.MousePos.y, io.DisplaySize.x, io.DisplaySize.y, hit);
    if (ImGui::IsMouseClicked(1)) { g_infPick = false; return; }
    if (ok && ImGui::IsMouseClicked(0) && g_infPts.size() < 64) { g_infPts.push_back(hit); g_infRoute.clear(); }
}
// route one leg A -> B; appends the straightened points (world, with heights over the ground) to out
static bool InfRouteLeg(V3 A, V3 B, const InfModeDef& M, std::vector<V3>& out, const std::vector<PathSeg>& roads) {
    const float S = 10;
    float x0 = std::min(A.x, B.x) - 300, z0 = std::min(A.z, B.z) - 300, x1 = std::max(A.x, B.x) + 300, z1 = std::max(A.z, B.z) + 300;
    int W = (int)((x1 - x0) / S) + 1, H = (int)((z1 - z0) / S) + 1;
    if ((long long)W * H > 400000) { float k = sqrtf(400000.0f / ((float)W * H)); W = (int)(W * k); H = (int)(H * k); }   // very long legs: coarser
    const float sx = (x1 - x0) / (W - 1), sz = (z1 - z0) / (H - 1);
    std::vector<float> hgt((size_t)W * H); std::vector<char> blk((size_t)W * H, 0); std::vector<float> extra((size_t)W * H, 0);
    unsigned rs = g_infSeed * 2654435761u + 17;
    // seeded smooth noise: a coarse random grid every 8 cells, interpolated
    int NW = W / 8 + 2, NH = H / 8 + 2; std::vector<float> nz((size_t)NW * NH);
    for (auto& v : nz) { rs = rs * 1664525u + 1013904223u; v = (rs >> 8) / 16777216.0f; }
    for (int j = 0; j < H; ++j) for (int i = 0; i < W; ++i) {
        float x = x0 + i * sx, z = z0 + j * sz; size_t c = (size_t)j * W + i;
        hgt[c] = eng::TerrainHeight(x, z);
        blk[c] = eng::Occupied(x, z) == 1 || (!g_infBridgeOn && hgt[c] < kInfWater);   // water: no bridges yet
        float fi = i / 8.0f, fj = j / 8.0f; int a = (int)fi, b = (int)fj; float u = fi - a, v = fj - b;
        float n = nz[(size_t)b * NW + a] * (1 - u) * (1 - v) + nz[(size_t)b * NW + a + 1] * u * (1 - v) + nz[(size_t)(b + 1) * NW + a] * (1 - u) * v + nz[(size_t)(b + 1) * NW + a + 1] * u * v;
        extra[c] = M.noise * (n - 0.5f) * 2;
    }
    for (auto& r : roads) {                  // existing roads: crossing costs a little (a junction), running along them more
        float L = hypotf(r.u2 - r.u1, r.v2 - r.v1); int n = std::max(1, (int)(L / 4));
        for (int k = 0; k <= n; ++k) {
            float x = r.u1 + (r.u2 - r.u1) * k / n, z = r.v1 + (r.v2 - r.v1) * k / n;
            int i = (int)lroundf((x - x0) / sx), j = (int)lroundf((z - z0) / sz);
            if (i >= 0 && j >= 0 && i < W && j < H) extra[(size_t)j * W + i] += M.roadW;
        }
    }
    auto cellOf = [&](V3 p) { int i = std::clamp((int)lroundf((p.x - x0) / sx), 0, W - 1), j = std::clamp((int)lroundf((p.z - z0) / sz), 0, H - 1); return (size_t)j * W + i; };
    size_t s = cellOf(A), g = cellOf(B);
    blk[s] = blk[g] = 0;
    static const int di[16] = { 1, 1, 0, -1, -1, -1, 0, 1, 2, 1, -1, -2, -2, -1, 1, 2 }, dj[16] = { 0, 1, 1, 1, 0, -1, -1, -1, 1, 2, 2, 1, -1, -2, -2, -1 };
    // state = cell x 16 incoming directions (turn penalty needs the direction)
    std::vector<float> dist((size_t)W * H * 16, 1e30f); std::vector<int> from((size_t)W * H * 16, -1);
    typedef std::pair<float, int> QE; std::priority_queue<QE, std::vector<QE>, std::greater<QE>> q;
    const int gi = (int)(g % W), gj = (int)(g / W);
    auto hEst = [&](int i, int j) { return hypotf((i - gi) * sx, (j - gj) * sz); };
    for (int d = 0; d < 16; ++d) { dist[s * 16 + d] = 0; }
    q.push({ hEst((int)(s % W), (int)(s / W)), (int)(s * 16) });
    int goal = -1, pops = 0;
    while (!q.empty() && pops < 4000000) {
        auto [f, st] = q.top(); q.pop(); ++pops;
        size_t c = (size_t)st / 16; int din = st % 16;
        int ci = (int)(c % W), cj = (int)(c / W);
        float dc = dist[st];
        if (f - hEst(ci, cj) > dc + 0.01f) continue;
        if (c == g) { goal = st; break; }
        for (int d = 0; d < 16; ++d) {
            int ni = ci + di[d], nj = cj + dj[d];
            if (ni < 0 || nj < 0 || ni >= W || nj >= H) continue;
            size_t n = (size_t)nj * W + ni;
            if (blk[n]) continue;
            if (d >= 8) {                         // knight move: both cells it passes free
                int ai = ci + (abs(di[d]) == 2 ? di[d] / 2 : 0), aj = cj + (abs(dj[d]) == 2 ? dj[d] / 2 : 0);
                int bi = ci + (abs(di[d]) == 2 ? di[d] / 2 : di[d]), bj = cj + (abs(dj[d]) == 2 ? dj[d] / 2 : dj[d]);
                if (blk[(size_t)aj * W + ai] || blk[(size_t)bj * W + bi]) continue; }
            float L = hypotf(di[d] * sx, dj[d] * sz), grade = fabsf(hgt[n] - hgt[c]) / L;
            float over = std::max(0.0f, grade - M.maxGrade);
            bool wet = hgt[n] < kInfWater || hgt[c] < kInfWater;
            if (wet) over = 0;                    // a bridge: the ground under it does not matter
            float cost = L * (1 + M.slopeW * grade * grade + 400 * over + extra[n] + (wet ? M.waterW : 0));
            if (c != s) {
                float a1 = atan2f((float)dj[din], (float)di[din]), a2 = atan2f((float)dj[d], (float)di[d]);
                float turn = fabsf(remainderf(a2 - a1, 6.2831853f));
                cost += M.turnW * turn * turn * S + (turn > 1.6f ? 1e4f : 0);   // no hairpins sharper than ~90 degrees
            }
            int ns = (int)(n * 16 + d);
            if (dc + cost < dist[ns]) { dist[ns] = dc + cost; from[ns] = st; q.push({ dc + cost + hEst(ni, nj), ns }); }
        }
    }
    if (goal < 0) { Log("infrastructure: no way found (%d x %d cells, %d steps)", W, H, pops); return false; }
    std::vector<size_t> cells;
    for (int st = goal; st >= 0; st = from[st]) { cells.push_back((size_t)st / 16); if (from[st] < 0) break; }
    std::reverse(cells.begin(), cells.end());
    auto P = [&](size_t c) { return V3{ x0 + (c % W) * sx, hgt[c], z0 + (c / W) * sz }; };
    // straighten: from the current point the farthest cell (up to 60 m) whose straight line keeps within 6 m of the
    // cell path, crosses no building and has no grade over the mode's limit by the ground under it
    std::vector<V3> pts{ A };
    size_t cur = 0;
    while (cur + 1 < cells.size()) {
        size_t best = cur + 1;
        for (size_t k = cur + 2; k < cells.size(); ++k) {
            V3 a = cur == 0 ? A : P(cells[cur]), b = k + 1 == cells.size() ? B : P(cells[k]);
            float L = hypotf(b.x - a.x, b.z - a.z);
            if (L > 60) break;
            bool ok = true;
            for (size_t m = cur + 1; m < k && ok; ++m) {        // the cells between stay near the line
                V3 c = P(cells[m]); float t = std::clamp(((c.x - a.x) * (b.x - a.x) + (c.z - a.z) * (b.z - a.z)) / (L * L), 0.0f, 1.0f);
                ok = hypotf(a.x + (b.x - a.x) * t - c.x, a.z + (b.z - a.z) * t - c.z) < 6;
            }
            for (int m = 1; m < 8 && ok; ++m) { float x = a.x + (b.x - a.x) * m / 8, z = a.z + (b.z - a.z) * m / 8; ok = eng::Occupied(x, z) != 1; }
            if (ok) best = k;
        }
        pts.push_back(best + 1 == cells.size() ? B : P(cells[best]));
        cur = best;
    }
    if (pts.size() > 2 && hypotf(pts.back().x - pts[pts.size() - 2].x, pts.back().z - pts[pts.size() - 2].z) < 10) pts.erase(pts.end() - 2);   // a last piece under 10 m
    for (auto& p : pts) p.y = eng::TerrainHeight(p.x, p.z);
    out.insert(out.end(), out.empty() ? pts.begin() : pts.begin() + 1, pts.end());
    Log("infrastructure: leg %.0f %.0f -> %.0f %.0f: %d x %d cells, %d steps, %d cells, %d pieces", A.x, A.z, B.x, B.z, W, H, pops, (int)cells.size(), (int)pts.size() - 1);
    return true;
}
static void InfMakeRoute() {
    g_infRoute.clear(); g_infLen = 0; g_infMaxGrade = 0; g_infRaised = 0; g_infBridges = 0;
    if (g_infPts.size() < 2) return;
    const InfModeDef& M = kInfModes[g_infMode];
    std::vector<PathSeg> roads;
    {   std::vector<std::vector<V3>> L; eng::ListNetLines(0xf7a0, L);
        for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) roads.push_back({ l[k].x, l[k].z, l[k + 1].x, l[k + 1].z }); }
    std::vector<V3> pts;
    for (size_t i = 1; i < g_infPts.size(); ++i)
        if (!InfRouteLeg(g_infPts[i - 1], g_infPts[i], M, pts, roads)) { g_infNote = T("Путь не найден: на пути вода (мосты пока не строятся) или точки окружены зданиями."); return; }
    // height profile: the road's own height at every point, steeper than the mode allows -> the low side is raised
    // (two passes, forward and back), at most 12 m over the ground; ha = height over the ground
    // over water: the points in the water are dropped, the two dry points round them become one bridge piece (the
    // game builds the bridge from bank to bank and sets its height itself)
    std::vector<char> bridgeTo;                              // bridgeTo[i]: the piece ending at point i is a bridge
    {   std::vector<V3> keep; std::vector<char> bt;
        for (size_t i = 0; i < pts.size(); ++i) {
            if (pts[i].y < kInfWater && i > 0 && i + 1 < pts.size()) continue;
            bool overWater = !keep.empty() && pts[i - 1].y < kInfWater;
            keep.push_back(pts[i]); bt.push_back(overWater);
        }
        pts.swap(keep); bridgeTo.swap(bt);
    }
    std::vector<float> h(pts.size()), L(pts.size(), 0), cap(pts.size());
    for (size_t i = 0; i < pts.size(); ++i) {
        h[i] = pts[i].y; cap[i] = pts[i].y + 12;
        if (bridgeTo[i] || (i + 1 < pts.size() && bridgeTo[i + 1])) cap[i] = pts[i].y;   // bridge ends stay on the bank
        if (i) L[i] = hypotf(pts[i].x - pts[i - 1].x, pts[i].z - pts[i - 1].z);
    }
    for (int it = 0; it < 4; ++it) {
        for (size_t i = 1; i < pts.size(); ++i) if (!bridgeTo[i]) h[i] = std::max(h[i], std::min(cap[i], h[i - 1] - M.maxGrade * L[i]));
        for (size_t i = pts.size() - 1; i-- > 0;) if (!bridgeTo[i + 1]) h[i] = std::max(h[i], std::min(cap[i], h[i + 1] - M.maxGrade * L[i + 1]));
    }
    h.front() = pts.front().y; h.back() = pts.back().y;      // the ends sit on the ground (they join other roads)
    for (size_t i = 1; i < pts.size(); ++i) {
        InfPiece pc{ pts[i - 1], pts[i], h[i - 1] - pts[i - 1].y, h[i] - pts[i].y, bridgeTo[i] != 0 };
        if (pc.bridge) { pc.ha = pc.hb = 0; ++g_infBridges; }
        g_infRoute.push_back(pc);
        g_infLen += L[i];
        if (!pc.bridge) g_infMaxGrade = std::max(g_infMaxGrade, fabsf(h[i] - h[i - 1]) / std::max(1.0f, L[i]));
        if (!pc.bridge && (pc.ha > 1 || pc.hb > 1)) ++g_infRaised;
    }
    char b[220]; snprintf(b, sizeof(b), T("Путь: %.0f м, %d кусков, наибольший уклон %.1f %%, насыпей %d, мостов %d"), g_infLen, (int)g_infRoute.size(), g_infMaxGrade * 100, g_infRaised, g_infBridges);
    g_infNote = b;
    float lo = 1e9f, hi = -1e9f; V3 low{}; for (auto& q : pts) { if (q.y < lo) { lo = q.y; low = q; } hi = std::max(hi, q.y); }
    Log("infrastructure: lowest point %.0f %.0f", low.x, low.z);
    Log("infrastructure: route mode %d seed %u: %.0f m, %d pieces, max grade %.1f %%, raised %d (over water %d), ground %.0f..%.0f m", g_infMode, g_infSeed, g_infLen, (int)g_infRoute.size(), g_infMaxGrade * 100, g_infRaised, g_infBridges, lo, hi);
}
static void InfBuild() {
    std::vector<eng::InstantJob> jobs;
    for (auto& p : g_infRoute) {
        const InfKind& k = p.bridge ? kInfBridgeKinds[g_infBridgeKind] : kInfRoads[g_infKind];
        eng::InstantJob j; j.kind = 1; j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.a = p.a; j.b = p.b; j.ha = p.ha; j.hb = p.hb;
        jobs.push_back(j);
    }
    eng::QueueInstant(jobs);
    char t[96]; snprintf(t, sizeof(t), T("В очереди %d кусков дороги"), (int)jobs.size()); g_infNote += "\n"; g_infNote += t;
    Log("infrastructure: %d road pieces queued", (int)jobs.size());
}
void InfDraw() {
    if (!g_infOpen || g_infPts.empty()) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (g_infRoute.empty()) {
        std::vector<V3> line;
        for (auto& p : g_infPts) { V3 w = p; w.y += 1; line.push_back(w); }
        DrawPolyline(dl, line, IM_COL32(90, 90, 90, 150), 2.0f);
    }
    for (auto& pc : g_infRoute) {             // pieces coloured by grade; raised ones orange
        float g = fabsf((pc.b.y + pc.hb) - (pc.a.y + pc.ha)) / std::max(1.0f, hypotf(pc.b.x - pc.a.x, pc.b.z - pc.a.z));
        ImU32 col = pc.bridge ? IM_COL32(70, 140, 230, 240) : pc.ha > 1 || pc.hb > 1 ? IM_COL32(240, 150, 40, 240) : g > 0.08f ? IM_COL32(220, 60, 50, 240) : g > 0.04f ? IM_COL32(230, 210, 60, 240) : IM_COL32(70, 190, 80, 240);
        std::vector<V3> seg;
        for (int k = 0; k <= 6; ++k) { V3 w{ pc.a.x + (pc.b.x - pc.a.x) * k / 6, 0, pc.a.z + (pc.b.z - pc.a.z) * k / 6 }; w.y = std::max(eng::TerrainHeight(w.x, w.z), pc.a.y + pc.ha + (pc.b.y + pc.hb - pc.a.y - pc.ha) * k / 6) + 1; seg.push_back(w); }
        DrawPolyline(dl, seg, col, 5.0f);
        ImVec2 sp; V3 e = pc.b; e.y += pc.hb + 1; if (Proj(e, sp)) dl->AddCircleFilled(sp, 2.5f, IM_COL32(40, 40, 40, 255));
    }
    for (auto& p : g_infPts) { ImVec2 sp; if (Proj(p, sp)) dl->AddCircleFilled(sp, 6, IM_COL32(146, 45, 38, 255)); }
}
void InfPanel() {
    ImGui::SetNextWindowSize(ImVec2(500, 420), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(760, 110), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("##dp_infra", &g_infOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    ImGui::TextColored(ImVec4(0.57f, 0.18f, 0.15f, 1), "%s", T("Инфраструктура: дорога между точками"));
    ImGui::Separator();
    if (ImGui::Button(g_infPick ? T("Готово (ПКМ)") : T("Точки на карте"))) g_infPick = !g_infPick;
    ImGui::SameLine(); if (ImGui::Button(T("Очистить"))) { g_infPts.clear(); g_infRoute.clear(); }
    ImGui::SameLine(); if (!g_infPts.empty() && ImGui::Button(T("Убрать последнюю"))) { g_infPts.pop_back(); g_infRoute.clear(); }
    auto kindCombo = [](const char* label, int& cur, const InfKind* list, int n) {
        if (void* ic = Icon(list[cur].tool)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(26, 26)); ImGui::SameLine(); }
        ImGui::SetNextItemWidth(230);
        if (ImGui::BeginCombo(label, T(list[cur].name))) {
            for (int k = 0; k < n; ++k) {
                ImGui::PushID(k);
                if (void* ic = Icon(list[k].tool)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(24, 24)); ImGui::SameLine(); }
                if (ImGui::Selectable(T(list[k].name), k == cur, 0, ImVec2(0, 24))) cur = k;
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
    };
    kindCombo(T("дорога"), g_infKind, kInfRoads, (int)(sizeof(kInfRoads) / sizeof(kInfRoads[0])));
    if (ImGui::Checkbox(T("мосты через воду"), &g_infBridgeOn)) g_infRoute.clear();
    if (g_infBridgeOn) kindCombo(T("мост"), g_infBridgeKind, kInfBridgeKinds, (int)(sizeof(kInfBridgeKinds) / sizeof(kInfBridgeKinds[0])));
    ImGui::SetNextItemWidth(220);
    if (ImGui::BeginCombo(T("режим"), T(kInfModes[g_infMode].name))) {
        for (int k = 0; k < 4; ++k) { if (ImGui::Selectable(T(kInfModes[k].name), k == g_infMode)) { g_infMode = k; g_infRoute.clear(); } ImGui::SetItemTooltip("%s", T(kInfModes[k].tip)); }
        ImGui::EndCombo();
    }
    ImGui::TextWrapped("%s", T(kInfModes[g_infMode].tip));
    ImGui::Text(T("Точек: %d"), (int)g_infPts.size());
    ImGui::BeginDisabled(g_infPts.size() < 2);
    if (ImGui::Button(T("Проложить путь"))) InfMakeRoute();
    ImGui::SameLine();
    if (ImGui::Button(T("Другой вариант"))) { g_infSeed = g_infSeed * 1103515245u + 12345u; InfMakeRoute(); }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(g_infRoute.empty() || eng::InstantBusy() || !eng::InstantSupported());
    if (ImGui::Button(T("Построить"))) InfBuild();
    ImGui::EndDisabled();
    if (!g_infNote.empty()) ImGui::TextWrapped("%s", g_infNote.c_str());
    ImGui::Separator();
    ImGui::TextWrapped("%s", T("Цвет: зелёный — ровно, жёлтый — до 8 %, красный — круче, оранжевый — насыпь, синий — мост."));
    ImGui::TextWrapped("%s", T("Пока нет: выемки и тоннели, ж/д, развязки и шоссе."));
    ImGui::End();
}

// ---- toolbar buttons 4-6 (same paper style as the others)
static bool g_setOpen = false;
static void ToolButton(const char* id, ImVec2 pos, bool& open, const char* tip, int pict) {
    const float sz = 54;
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4, 4));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    ImGui::Begin(id, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove);
    ImVec2 p = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##b", ImVec2(sz, sz))) open = !open;
    bool hov = ImGui::IsItemHovered();
    ImGui::SetItemTooltip("%s", tip);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 q(p.x + sz, p.y + sz);
    dl->AddRectFilled(ImVec2(p.x + 2, p.y + 3), ImVec2(q.x + 2, q.y + 3), IM_COL32(0, 0, 0, 70), 5);
    dl->AddRectFilled(p, q, open ? IM_COL32(250, 236, 200, 255) : hov ? IM_COL32(246, 234, 206, 255) : IM_COL32(233, 222, 196, 255), 5);
    dl->AddRect(p, q, open ? IM_COL32(146, 45, 38, 255) : IM_COL32(120, 92, 62, 255), 5, 0, open ? 3.0f : 1.5f);
    const ImU32 dark = IM_COL32(90, 82, 74, 255), red = IM_COL32(146, 45, 38, 255), light = IM_COL32(250, 240, 215, 255), brown = IM_COL32(120, 92, 62, 255);
    if (pict == 0) {            // road with a bridge arc and lane marks
        dl->AddQuadFilled(ImVec2(p.x + 20, p.y + 8), ImVec2(p.x + 34, p.y + 8), ImVec2(p.x + 46, p.y + 47), ImVec2(p.x + 8, p.y + 47), dark);
        for (int k = 0; k < 4; ++k) { float y = p.y + 12 + k * 9.0f; dl->AddLine(ImVec2(p.x + 27, y), ImVec2(p.x + 27, y + 4), light, 2.0f); }
        dl->PathArcTo(ImVec2(p.x + 27, p.y + 40), 18, 3.6f, 5.8f); dl->PathStroke(red, 0, 2.5f);
    } else if (pict == 1) {     // bus
        dl->AddRectFilled(ImVec2(p.x + 8, p.y + 16), ImVec2(p.x + 46, p.y + 40), red, 4);
        for (int k = 0; k < 4; ++k) dl->AddRectFilled(ImVec2(p.x + 11 + k * 8.5f, p.y + 20), ImVec2(p.x + 17 + k * 8.5f, p.y + 28), light);
        dl->AddCircleFilled(ImVec2(p.x + 16, p.y + 41), 4, dark); dl->AddCircleFilled(ImVec2(p.x + 38, p.y + 41), 4, dark);
        dl->AddLine(ImVec2(p.x + 6, p.y + 47), ImVec2(q.x - 6, p.y + 47), brown, 2.0f);
    } else {                    // gear
        ImVec2 c(p.x + sz / 2, p.y + sz / 2);
        for (int k = 0; k < 8; ++k) { float a = k * 0.785f; dl->AddLine(ImVec2(c.x + cosf(a) * 10, c.y + sinf(a) * 10), ImVec2(c.x + cosf(a) * 19, c.y + sinf(a) * 19), brown, 6.0f); }
        dl->AddCircleFilled(c, 14, brown); dl->AddCircleFilled(c, 6, IM_COL32(233, 222, 196, 255));
    }
    ButtonGameIcon(dl, p, sz, pict == 0 ? "infrastructure_roads.png" : pict == 1 ? "tool_busstop.png" : "system_map_settings.png", open, IM_COL32(146, 45, 38, 255));
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}
void SettingsPanel();
// test: DistrictPlanner.uitest = "tr <km> <passengers a day>" | "inf" | "set" | "off" - opens a panel (screenshots)
static void UiTestTick() {
    static DWORD last = 0; if (GetTickCount() - last < 1000) return; last = GetTickCount();
    {   std::wstring fg = GameDir() + L"DistrictPlanner.goto";         // test: "x z" - the view flies there
        if (FILE* f = _wfopen(fg.c_str(), L"r")) { float x, z; int n = fscanf(f, "%f %f", &x, &z); fclose(f); DeleteFileW(fg.c_str()); if (n == 2) ViewGoTo(x, z); }
    }
    {   std::wstring fh = GameDir() + L"DistrictPlanner.hprobe";       // test: "x z dx n" - ground heights along x
        if (FILE* f = _wfopen(fh.c_str(), L"r")) { float x, z, dx; int n; int k = fscanf(f, "%f %f %f %d", &x, &z, &dx, &n); fclose(f); DeleteFileW(fh.c_str());
            if (k == 4) { std::string o; char b[32]; for (int i = 0; i < n && i < 200; ++i) { snprintf(b, sizeof(b), " %.1f", eng::TerrainHeight(x + dx * i, z)); o += b; } Log("hprobe %.0f %.0f step %.0f:%s", x, z, dx, o.c_str()); } }
    }
    // DistrictPlanner.inftest: "mode build seed dx1 dz1 dx2 dz2 [...]" - points relative to the view centre, routed,
    // built when build is 1
    {   std::wstring fi = GameDir() + L"DistrictPlanner.inftest";
        if (FILE* f = _wfopen(fi.c_str(), L"r")) {
            int mode = 0, build = 0; unsigned seed = 1; std::vector<float> v; float x;
            if (fscanf(f, "%d %d %u", &mode, &build, &seed) == 3) while (fscanf(f, "%f", &x) == 1) v.push_back(x);
            fclose(f);
            V3 c;
            if (!eng::InstantBusy() && ViewCentre(c) && DeleteFileW(fi.c_str())) {
                g_infMode = std::clamp(mode, 0, 3); g_infSeed = seed; g_infPts.clear(); g_infOpen = true;
                for (size_t k = 0; k + 1 < v.size(); k += 2) { V3 p{ c.x + v[k], 0, c.z + v[k + 1] }; p.y = eng::TerrainHeight(p.x, p.z); g_infPts.push_back(p); }
                InfMakeRoute();
                if (build && !g_infRoute.empty()) InfBuild();
            }
        }
    }
    std::wstring fn = GameDir() + L"DistrictPlanner.uitest";
    FILE* f = _wfopen(fn.c_str(), L"r"); if (!f) return;
    char w[16] = ""; float a = 0; int b = 0; int got = fscanf(f, "%15s %f %d", w, &a, &b); fclose(f); DeleteFileW(fn.c_str());
    if (got < 1) return;
    std::string c = w;
    if (c == "tr") { g_trOpen = true; g_trPts.clear(); if (got >= 2) g_trKm = a; if (got >= 3) g_trPerDay = b; }
    else if (c == "inf") g_infOpen = true; else if (c == "set") g_setOpen = true;
    else if (c == "off") g_trOpen = g_infOpen = g_setOpen = false;
    Log("uitest: %s", w);
}

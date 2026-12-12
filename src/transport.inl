// Public transport calculator (user, 2026-11-28): points of a route (A ... B, stops between), passengers a day one
// way -> which kind of transport suits it and how many of which vehicles the game sells. Vehicle data and pictures
// come from the game's own files: media_soviet/{vehicles,trains,helicopters,airplanes}/<id>/script.ini + preview.dds
// (also dlc*/vehicles). Included into ui.cpp after industry.inl.

struct TrVeh {
    std::string id, name; int kind = 0;           // 0 bus, 1 tram, 2 metro, 3 passenger train (wagon), 4 helicopter, 5 airplane
    int cap = 0; float speed = 0, cost = 0; int y1 = 0, y2 = 9999; std::wstring preview; void* tex = nullptr; bool texTried = false;
    int cur = 0; std::string country;             // cur: 1 roubles ($COST_RUB), 2 dollars ($COST_USD); country from $COUNTRY (a text id)
};
static std::vector<TrVeh> g_trVeh; static std::vector<TrVeh> g_trLocos;   // locomotives for passenger trains (no seats)
static bool g_trOpen = false, g_trPick = false;
static std::vector<V3> g_trPts;
static int g_trPerDay = 2000, g_trYear = 1980, g_trPeakPct = 15; static float g_trKm = 0; static bool g_trOnlyNow = true;
// filters (user, 2026-11-28): bought for roubles / dollars, country of the maker
static int g_trCur = 0; static std::string g_trCountry;
static int g_trKinds = 0x7f;       // which kinds are shown (user, 2026-11-30: "a filter by the kind of transport")
static const char* TrKindName(int k) {
    static const char* ru[] = { "Автобус", "Трамвай", "Метро", "Поезд", "Вертолёт", "Самолёт", "Троллейбус" };
    return T(ru[std::clamp(k, 0, 6)]);
}

static void TrLoad() {
    static int gen = -1;                          // names are in the interface language: re-read after a change
    if (gen == i18n::gen && (!g_trVeh.empty() || !g_trLocos.empty())) return;
    gen = i18n::gen; g_trVeh.clear(); g_trLocos.clear(); g_trCountry.clear();
    std::wstring media = GameDir() + L"media_soviet\\";
    std::vector<std::wstring> dirs = { L"vehicles", L"trains", L"helicopters", L"airplanes" };
    for (int d = 2; d <= 5; ++d) dirs.push_back(L"dlc" + std::to_wstring(d) + L"\\vehicles");
    std::map<std::string, int> wagonCap;              // trainset wagons of trams / metro
    struct Raw { TrVeh v; std::string type, set; bool tram = false, metro = false, loco = false, pass = false, trolley = false; };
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
                else if (k == "SOUND_PARAMS" && strstr(rest, "trolleybus")) r.trolley = true;   // trolleybuses: only their sound (and the folder bust_) tells
                else if (k == "NAME") nameId = atoi(rest);
                else if (k == "NAME_STR") { nameStr = rest; while (!nameStr.empty() && (nameStr.back() == '\n' || nameStr.back() == '\r')) nameStr.pop_back(); }
                else if (k == "MOVEMENT_SPEED") r.v.speed = (float)atof(rest);
                else if (k == "RESOURCE_CAPACITY") r.v.cap = atoi(rest);
                else if (k == "RESOURCE_TRANSPORT_TYPE") r.pass = strstr(rest, "PASSANGER") != nullptr;
                else if (k == "COST_RUB" || k == "COST_USD") { r.v.cost = (float)atof(rest); r.v.cur = k == "COST_RUB" ? 1 : 2; }
                else if (k == "COUNTRY") r.v.country = catalog::GameText(atoi(rest));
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
        if (r.type.find("VEHICLETYPE_ROAD") != std::string::npos) { if (!r.pass || v.cap < 10) continue; v.kind = (r.trolley || v.id.rfind("bust_", 0) == 0) ? 6 : 0; }   // buses (not cars), trolleybuses apart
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
    // prices as the game sells them (user, 2026-11-30: "the prices are wrong" - every file says COST_RUB 4300)
    std::map<std::string, std::pair<int, int>> pr;
    int priced = 0;
    if (eng::VehiclePrices(pr)) {
        auto fix = [&](TrVeh& v) { std::string k = v.id; for (auto& c : k) c = (char)tolower((unsigned char)c);
            auto it = pr.find(k); if (it == pr.end()) return;
            if (it->second.first > 0) { v.cost = (float)it->second.first; v.cur = 1; } else if (it->second.second > 0) { v.cost = (float)it->second.second; v.cur = 2; }
            ++priced; };
        for (auto& v : g_trVeh) fix(v); for (auto& v : g_trLocos) fix(v);
    }
    Log("transport: %d passenger vehicles, %d locomotives read from the game files, %d priced from the game (%d types)", (int)g_trVeh.size(), (int)g_trLocos.size(), priced, (int)pr.size());
    for (auto& v : g_trVeh) if (v.id == "bus_lz677" || v.id == "bus_zil_158" || v.id == "bus_krs_sl11") Log("transport: price %s %.0f %s", v.id.c_str(), v.cost, v.cur == 1 ? "RUB" : "USD");
}

// A loaded DDS (DXT1/3/5) or PNG picture of a vehicle, the first time it is drawn.

static void* TrTex(TrVeh& v) { if (!v.texTried) { v.texTried = true; v.tex = LoadDdsTexture(v.preview); } return v.tex; }

struct TrResult { int veh; int count; int wagons; float interval, roundMin, perHour; float score; int loco = -1; float total = 0, eff = 0, speed = 0; };
static int g_trSort = 0;           // 0 fitness, 1 price of the whole route, 2 speed, 3 seats, 4 efficiency (seats an hour per price)
static float TrKm() {
    if (g_trPts.size() >= 2) { float s = 0; for (size_t i = 1; i < g_trPts.size(); ++i) s += hypotf(g_trPts[i].x - g_trPts[i - 1].x, g_trPts[i].z - g_trPts[i - 1].z); return s / 1000.0f; }
    return g_trKm;
}
// How well a kind suits a route of L km with P passengers an hour one way (1 = made for it, 0 = no).
static float TrSuit(int kind, float L, float P) {
    switch (kind) {
    case 0: return (L <= 25 ? 1.0f : 25 / L) * (P <= 1500 ? 1.0f : 1500 / P);
    case 6: return (L <= 20 ? 1.0f : 20 / L) * (P <= 1800 ? 1.0f : 1800 / P);      // trolleybus: town routes under its wires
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
    // the locomotive for passenger trains (user, 2026-11-29: "trains are locomotive + wagons, pick which and how many"):
    // the fastest one on sale this year (in the chosen currency), the cheaper one of equal speed
    int locoI = -1;
    for (size_t k = 0; k < g_trLocos.size(); ++k) {
        const TrVeh& l = g_trLocos[k];
        if (g_trOnlyNow && (g_trYear < l.y1 || g_trYear > l.y2)) continue;
        if (g_trCur && l.cur != g_trCur) continue;
        if (locoI < 0 || l.speed > g_trLocos[locoI].speed + 1 || (fabsf(l.speed - g_trLocos[locoI].speed) <= 1 && l.cost < g_trLocos[locoI].cost)) locoI = (int)k;
    }
    float bestLoco = locoI >= 0 ? g_trLocos[locoI].speed : 0;
    for (size_t i = 0; i < g_trVeh.size(); ++i) {
        const TrVeh& v = g_trVeh[i];
        if (g_trOnlyNow && (g_trYear < v.y1 || g_trYear > v.y2)) continue;
        if (g_trCur && v.cur != g_trCur) continue;
        if (!g_trCountry.empty() && v.country != g_trCountry) continue;
        if (!(g_trKinds >> v.kind & 1)) continue;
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
        r.speed = speed;
        if (v.kind == 3) { r.loco = locoI; r.total = count * (v.cost * wagons + (locoI >= 0 ? g_trLocos[locoI].cost : 0)); }
        else r.total = count * v.cost;
        r.eff = r.total > 0 ? perVehHour * count / r.total * 1000.0f : 0;
        float suit = TrSuit(v.kind, L, P);
        r.score = suit * 100 - count * 0.8f - (r.interval > 30 ? (r.interval - 30) * 0.5f : 0) + speed * 0.02f;
        out.push_back(r);
    }
    std::sort(out.begin(), out.end(), [](const TrResult& a, const TrResult& b) {
        switch (g_trSort) {
        case 1: return (a.total > 0 ? a.total : 1e12f) < (b.total > 0 ? b.total : 1e12f);
        case 2: return a.speed > b.speed;
        case 3: return a.perHour * a.count > b.perHour * b.count;
        case 4: return a.eff > b.eff;
        default: return a.score > b.score;
        } });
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
    if (!ImGui::Begin("##dp_transport", &g_trOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; } WrapText(); TitleVersion(false);
    ImGui::TextColored(ImVec4(0.57f, 0.18f, 0.15f, 1), "%s", T("Общественный транспорт: калькулятор"));
    ImGui::Separator();
    if (ImGui::Button(g_trPick ? T("Готово (ПКМ)") : T("Точки на карте"))) g_trPick = !g_trPick;
    FlowSameLine(BtnW(T("Очистить"), false)); if (ImGui::Button(T("Очистить"))) g_trPts.clear();
    FlowSameLine(); ImGui::TextDisabled("%s", T("A, остановки, B — щелчками по земле"));
    if (g_trPts.size() < 2) { ImGui::SetNextItemWidth(FitW(120)); ImGui::InputFloat(NL(T("Длина маршрута, км")), &g_trKm, 0.5f, 5.0f, "%.1f"); }
    else ImGui::Text(T("Длина маршрута: %.1f км, остановок между A и B: %d"), TrKm(), (int)g_trPts.size() - 2);
    ImGui::SetNextItemWidth(FitW(120)); ImGui::InputInt(NL(T("Пассажиров в день в одну сторону")), &g_trPerDay, 100, 1000); g_trPerDay = std::max(0, g_trPerDay);
    ImGui::SetNextItemWidth(FitW(120)); ImGui::SliderInt(NL(T("Доля часа пик, %")), &g_trPeakPct, 5, 40);
    ImGui::SetNextItemWidth(FitW(120)); ImGui::InputInt(NL(T("Год")), &g_trYear, 1, 10); FlowSameLine(CheckW(T("только доступные в этом году"))); ImGui::Checkbox(T("только доступные в этом году"), &g_trOnlyNow);
    {   const char* curs[3] = { T("любая валюта"), T("за рубли"), T("за доллары") };
        ImGui::SetNextItemWidth(FitW(150)); ImGui::Combo(NL(T("валюта")), &g_trCur, curs, 3);
        FlowSameLine();
        static std::vector<std::string> countries; static int cgen = -1;
        if (cgen != i18n::gen) { countries.clear(); cgen = i18n::gen; }
        if (countries.empty()) { for (auto& v : g_trVeh) if (!v.country.empty() && std::find(countries.begin(), countries.end(), v.country) == countries.end()) countries.push_back(v.country); std::sort(countries.begin(), countries.end()); }
        ImGui::SetNextItemWidth(FitW(170));
        if (ImGui::BeginCombo(NL(T("страна")), g_trCountry.empty() ? T("все страны") : g_trCountry.c_str())) {
            if (ImGui::Selectable(T("все страны"), g_trCountry.empty())) g_trCountry.clear();
            for (auto& c : countries) if (ImGui::Selectable(c.c_str(), c == g_trCountry)) g_trCountry = c;
            ImGui::EndCombo();
        }
    }
    {   static const int order[7] = { 0, 6, 1, 2, 3, 4, 5 };   // bus, trolleybus, tram, metro, train, helicopter, plane
        for (int q = 0; q < 7; ++q) {
            int k = order[q]; if (q) FlowSameLine(CheckW(TrKindName(k)));
            bool on = g_trKinds >> k & 1;
            if (ImGui::Checkbox(TrKindName(k), &on)) g_trKinds = on ? g_trKinds | (1 << k) : g_trKinds & ~(1 << k);
        }
    }
    {   const char* sorts[5] = { T("по пригодности"), T("по цене всего маршрута"), T("по скорости"), T("по вместимости"), T("по эффективности") };
        ImGui::SetNextItemWidth(FitW(220)); ImGui::Combo(NL(T("сортировка")), &g_trSort, sorts, 5);
        ImGui::SetItemTooltip("%s", T("Эффективность — сколько мест в час даёт весь парк машин на каждую 1000 цены покупки (считает мод)."));
    }
    auto res = TrCompute();
    ImGui::Separator();
    if (res.empty()) { ImGui::TextDisabled("%s", T("Задайте маршрут и число пассажиров.")); ImGui::End(); return; }
    // the best kind first, then up to 3 models of each of the 3 best kinds
    std::vector<int> kinds; for (auto& r : res) { int k = g_trVeh[r.veh].kind; if (std::find(kinds.begin(), kinds.end(), k) == kinds.end()) kinds.push_back(k); }
    ImGui::Text(T("Лучше всего подходит: %s"), TrKindName(kinds[0]));
    ImGui::BeginChild("##trres", ImVec2(0, 0)); WrapText();
    for (size_t ki = 0; ki < kinds.size(); ++ki) {         // every kind (trains were hidden behind the best three)
        ImGui::SeparatorText(TrKindName(kinds[ki]));
        int shown = 0;
        for (auto& r : res) {
            TrVeh& v = g_trVeh[r.veh];
            if (v.kind != kinds[ki] || shown >= 4) continue;
            ++shown;
            ImGui::PushID(r.veh);
            if (void* t = TrTex(v)) { ImGui::Image((ImTextureID)t, ImVec2(96, 48)); FlowSameLine(); }
            ImGui::BeginGroup();
            ImGui::PushTextWrapPos(0.0f);       // long lines wrap at the panel edge instead of being cut
            ImGui::Text("%s  (%d-%d)", v.name.c_str(), v.y1, v.y2);
            if (v.kind == 3) {
                ImGui::Text(T("%d поездов по %d вагонов (%d мест), интервал %.0f мин"), r.count, r.wagons, v.cap * r.wagons, r.interval);
                if (r.loco >= 0) ImGui::TextDisabled(T("локомотив: %s (%.0f км/ч, цена %.0f %s)"), g_trLocos[r.loco].name.c_str(), g_trLocos[r.loco].speed, g_trLocos[r.loco].cost, g_trLocos[r.loco].cur == 1 ? T("руб.") : "$");
            }
            else ImGui::Text(T("%d шт. по %d мест, интервал %.0f мин"), r.count, v.cap, r.interval);
            ImGui::TextDisabled(T("круг %.0f мин, %.0f пасс./ч на машину, скорость %.0f км/ч"), r.roundMin, r.perHour, r.speed);
            if (v.cost > 0 || !v.country.empty())
                ImGui::TextDisabled("%s%.0f %s%s%s", T("цена "), v.cost, v.cur == 1 ? T("руб.") : v.cur == 2 ? "$" : "", v.country.empty() ? "" : "  ·  ", v.country.c_str());
            if (r.total > 0) ImGui::TextDisabled(T("весь маршрут: %.0f %s, %.0f мест/ч, эффективность %.1f"), r.total, v.cur == 1 ? T("руб.") : "$", r.perHour * r.count, r.eff);
            ImGui::PopTextWrapPos();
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
static bool g_icOpen = false, g_icEmbedded = false, g_icTabReq = false;   // the interchanges shown as a tab of the infrastructure window
void IcBody();
static bool g_icOpenReq = false, g_icCloseReq = false;   // the interchanges window asked for (opened in interchange.inl)
static bool g_trafficTab = false, g_tfArrows = true;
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
// Rail (network G+0xf908, G+0xf9a8 in build 26898154) and tunnels, recorded the same way: rail type/sub as below,
// rail bridges type 10, tunnels type 20 (road_tunel sub 0, road_tunel_e sub 1, rail_tunel sub 0). A tunnel is one piece
// from portal to portal with both ends 3+ m under the ground (at ground level the game refuses it); the approach
// pieces may run down into the portal (the game digs the cutting).
static const InfKind kInfRails[] = {
    { "rail_wood", "ж/д на деревянных шпалах", 0, 0 }, { "rail_concrete", "ж/д на бетонных шпалах", 1, 0 },
    { "rail_eletric", "ж/д электрифицированная", 2, 0 }, { "rail_eletric_wood", "ж/д электрифицированная, дерев. шпалы", 0, 1 },
    { "rail_metro", "метро", 4, 0 },
};
static const InfKind kInfRailBridges[] = { { "rail_bridge", "ж/д мост", 10, 0 }, { "rail_bridge_new1", "ж/д мост новый", 10, 1 } };
static const InfKind kInfRoadTunnels[] = { { "road_tunel", "тоннель", 20, 0 }, { "road_tunel_e", "тоннель с освещением", 20, 1 } };
static const InfKind kInfRailTunnels[] = { { "rail_tunel", "ж/д тоннель", 20, 0 } };
const float kInfPortal = -4.0f;                 // tunnel ends: metres under the ground
static int g_infNet = 0, g_infRailKind = 1, g_infRailBridge = 0, g_infTunnelKind = 0;
static bool g_infTunnelOn = true;
// Rail stations (user, 2026-11-28): a station stands at every intermediate point of a rail route, along the chord of
// its neighbours; its track runs through the building (RAIL_ALLOWPASS pairs: small passenger station x -20.3 .. 19.5 at
// z = +-3), the route is led to its two track ends by straight pieces 40 m long. Junctions: a route end within 40 m of a
// road (60 m of a joint of rail pieces) is moved onto it; the joining piece is built first, from the existing line.
static bool g_infStations = true, g_infJoin = true; static int g_infStationType = -1;
struct InfStation { int type; V3 origin; float ang; V3 e1, e2; bool two = false; V3 f1, f2, a1, a2; };   // f: the second track's ends; a: where the straight approaches start
static std::vector<InfStation> g_infStationList;
static int g_infJoined = 0;
// the station's through track: a pair of rail connections on one line, ends on opposite sides of the model origin
static bool InfStationTrack(const BuildingType& t, Conn& c1, Conn& c2, Conn* d1 = nullptr, Conn* d2 = nullptr) {
    bool found = false; float bestOff = -1e9f;
    for (size_t i = 0; i < t.railConns.size(); ++i) for (size_t k = 0; k < t.railConns.size(); ++k) {
        const Conn &a = t.railConns[i], &b = t.railConns[k];
        bool alongX = fabsf(a.z - b.z) < 0.1f && a.x < 0 && b.x > 0, alongZ = fabsf(a.x - b.x) < 0.1f && a.z < 0 && b.z > 0;
        if (!alongX && !alongZ) continue;
        if (hypotf(b.x - a.x, b.z - a.z) < 15) continue;   // two ends of one side (the station's two tracks) are not a track
        float off = alongX ? a.z : a.x;                    // the first track (largest offset), like the game's own pick
        if (!found || off > bestOff) { found = true; bestOff = off; c1 = a; c2 = b; }
    }
    if (found && d1 && d2) {     // the second through track: the nearest one beside the first (d1 stays as it was if none)
        const bool alongX = fabsf(c1.z - c2.z) < 0.1f; float next = -1e9f;
        for (auto& a : t.railConns) for (auto& b : t.railConns) {
            const bool same = alongX ? fabsf(a.z - b.z) < 0.1f && a.x < 0 && b.x > 0 : fabsf(a.x - b.x) < 0.1f && a.z < 0 && b.z > 0;
            const float off = alongX ? a.z : a.x;
            if (same && hypotf(b.x - a.x, b.z - a.z) >= 15 && off < bestOff - 1 && off > next) { next = off; *d1 = a; *d2 = b; }
        }
    }
    return found;
}
static const std::vector<int>& InfStationTypes() {
    static std::vector<int> v; static bool done = false;
    if (done) return v;
    done = true;
    const auto& all = catalog::All();
    for (size_t i = 0; i < all.size(); ++i) {
        Conn a, b;
        if (all[i].category.find("STATION") != std::string::npos && InfStationTrack(all[i], a, b) && hypotf(b.x - a.x, b.z - a.z) > 20) v.push_back((int)i);
    }
    { std::string names; for (int t : v) names += " " + all[t].id; Log("infrastructure: %d rail station types:%s (catalog %d)", (int)v.size(), names.c_str(), (int)all.size()); }
    return v;
}
// side: with a second line, the station is turned so that its second track lies on that line's side
static bool InfPlaceStation(int type, V3 P, float theta, InfStation& st, bool side = false) {
    const BuildingType& t = catalog::All()[type];
    Conn c1, c2, d1{}, d2{}; if (!InfStationTrack(t, c1, c2, &d1, &d2)) return false;
    st.two = hypotf(d2.x - d1.x, d2.z - d1.z) >= 15;
    float alpha = atan2f(c2.z - c1.z, c2.x - c1.x), phi = theta - alpha;
    auto R = [&](float x, float z) { return V3{ cosf(phi) * x - sinf(phi) * z, 0, sinf(phi) * x + cosf(phi) * z }; };
    V3 m = R((c1.x + c2.x) / 2, (c1.z + c2.z) / 2);
    st.type = type; st.ang = phi;
    st.origin = { P.x - m.x, 0, P.z - m.z };
    V3 a = R(c1.x, c1.z), b = R(c2.x, c2.z);
    st.e1 = { st.origin.x + a.x, 0, st.origin.z + a.z }; st.e2 = { st.origin.x + b.x, 0, st.origin.z + b.z };
    V3 c = R(d1.x, d1.z), d = R(d2.x, d2.z);
    st.f1 = { st.origin.x + c.x, 0, st.origin.z + c.z }; st.f2 = { st.origin.x + d.x, 0, st.origin.z + d.z };
    // the parallel line lies at +n = (-sin, cos) of the travel direction
    if (side && st.two && (st.f1.x - st.e1.x) * -sinf(theta) + (st.f1.z - st.e1.z) * cosf(theta) < 0) {
        if (!InfPlaceStation(type, P, theta + 3.14159265f, st)) return false;
        std::swap(st.e1, st.e2); std::swap(st.f1, st.f2);
        return true;
    }
    for (V3* q : { &st.origin, &st.e1, &st.e2, &st.f1, &st.f2 }) q->y = eng::TerrainHeight(q->x, q->z);
    return true;
}
static int g_infKind = 2, g_infBridgeKind = 3;
static bool g_infBridgeOn = true;            // bridges over water: the game refused raised road pieces with every bridge
                                             // tool tried (road_bridge, _concrete, _wood; sub 0/1) - test switch only
struct InfPiece { V3 a, b; float ha, hb; bool bridge = false, tunnel = false; int join = 0; bool curve = false; bool rev = false; };   // rev: built from b to a (straight) - it ends in the middle of a game road   // curve: an arc continuing the previous piece   // join: 1 a, 2 b lies on an existing track
static std::vector<V3> g_infTightBanks;   // bridge banks a corner arc comes within 10 m of (those bridges are not lengthened)
// a boulevard: the second carriageway may be of its own kind (tram on one side only) and a railway for trains may run
// between the two (the game has no road with rails in it; two roads and a track side by side it takes, 16 m apart on)
static std::vector<InfPiece> g_infMid; static int g_infKind2 = -1; static bool g_infMidRail = false;
// the least distance between the axes of the two lines (in game 2026-12-11, one tight S-bend each: 18 m - road and rail between
// the lanes 0 refused of 193; 16 m - 9 of 166; 13 m with the rail between - 17 of 76 rail pieces): the two lines of a bend need the room
static const float kInfParallelMin = 18.0f;
static const float kInfRailParallelMin = 3.5f;   // rail: tracks 3.5 m apart were taken on straights and in bends (R 80, and 5 m apart down to R 25), in game 2026-12-11
static inline float InfPD() { return g_infNet == 1 ? g_infRailParDist : g_infParallelDist; }   // the distance of the network being planned
static std::vector<InfPiece> g_infRoute, g_infRoute2; static float g_infLen = 0, g_infMaxGrade = 0; static int g_infRaised = 0, g_infBridges = 0, g_infTunnels = 0, g_infCuts = 0;
// Water (without bridges the route goes round it): the game has one water level for the whole map at height 0 (measured across a river: banks 3.8 m, bed -6 m,
// the shore line at 0..0.3 m); ground under 0.5 m is water, crossed by a bridge piece from bank to bank.
const float kInfWater = 0.5f;
struct InfModeDef { const char* name; const char* tip; float maxGrade, slopeW, turnW, roadW, noise, waterW, tunnelW; };
static const InfModeDef kInfModes[] = {
    { "баланс", "Уклон до 8 %, умеренные повороты, мосты там, где обход намного длиннее.", 0.08f, 25, 4, 1.5f, 0.10f, 6, 3 },
    { "экономия", "Меньше насыпей и мостов: держится рельефа, уклон до 10 %, обходит воду, даже если дорога выходит длиннее.", 0.10f, 60, 2, 1.2f, 0.08f, 25, 8 },
    { "кратчайший", "Почти прямо: уклон до 15 %, мосты через воду без обходов, обходы только вокруг зданий.", 0.15f, 4, 1, 1.0f, 0.04f, 1.5f, 1 },
    { "по ландшафту", "Уклон до 5 %, вдоль склонов и серпантином, плавные изгибы — для гор и живописных дорог.", 0.05f, 120, 0.5f, 2.0f, 0.15f, 10, 5 },
};
void InfPicking() {
    if (!g_infPick) return;
    ImGuiIO& io = ImGui::GetIO();
    V3 hit; bool ok = !io.WantCaptureMouse && eng::ScreenToTerrain(io.MousePos.x, io.MousePos.y, io.DisplaySize.x, io.DisplaySize.y, hit);
    if (ImGui::IsMouseClicked(1)) { g_infPick = false; return; }
    if (ok && ImGui::IsMouseClicked(0) && g_infPts.size() < 64) { g_infPts.push_back(hit); g_infRoute.clear(); }
}
// route one leg A -> B; appends the straightened points (world, with heights over the ground) to out
// where a road end joins: a joint within 12 m is taken itself (a T split nearer to a joint leaves a stub the game
// refuses; "6 m back from the road's end", in game 2026-12-07)
static void InfOntoJoint(V3& p) {
    std::vector<eng::NetPiece> P; std::vector<eng::NetNode> N; eng::ListNetPieces(0xf7a0, P, N);
    float best = 12.0f; const eng::NetNode* to = nullptr;
    for (auto& n : N) { const float d = hypotf(n.p.x - p.x, n.p.z - p.z); if (d < best) { best = d; to = &n; } }
    if (to) { p.x = to->p.x; p.z = to->p.z; p.y = eng::TerrainHeight(p.x, p.z); }
}
// crossing of the segments a-b and c-d: t along a-b (0..1)
static bool InfCrossAt(const V3& a, const V3& b, const V3& c, const V3& d, float& t) {
    const float rx = b.x - a.x, rz = b.z - a.z, sx = d.x - c.x, sz = d.z - c.z, den = rx * sz - rz * sx;
    if (fabsf(den) < 1e-4f) return false;
    t = ((c.x - a.x) * sz - (c.z - a.z) * sx) / den;
    const float u = ((c.x - a.x) * rz - (c.z - a.z) * rx) / den;
    return t >= 0 && t <= 1 && u >= -0.02f && u <= 1.02f;
}
// The parallel line joins the road its main line joined (it used to end loose beside it, or on it unsnapped: refused):
// its end goes where its own end piece meets the road, up to 30 m out or 25 m in.
static void InfJoinParallel(bool start, const std::vector<std::vector<V3>>& roads) {
    if (g_infRoute2.empty()) return;
    InfPiece& p = start ? g_infRoute2.front() : g_infRoute2.back();
    if (p.bridge || p.tunnel) return;
    const V3 end = start ? p.a : p.b, other = start ? p.b : p.a;
    const float L = std::max(1.0f, hypotf(other.x - end.x, other.z - end.z)), ux = (other.x - end.x) / L, uz = (other.z - end.z) / L;
    const V3 s0{ end.x - ux * 30, 0, end.z - uz * 30 }, s1{ end.x + ux * 25, 0, end.z + uz * 25 };
    float best = 1e9f; V3 hit{};
    for (auto& l : roads) for (size_t k = 0; k + 1 < l.size(); ++k) {
        float t; if (!InfCrossAt(s0, s1, l[k], l[k + 1], t)) continue;
        const float off = fabsf(t * 55 - 30);
        if (off < best) { best = off; hit = { s0.x + (s1.x - s0.x) * t, 0, s0.z + (s1.z - s0.z) * t }; }
    }
    if (best > 30) return;
    hit.y = eng::TerrainHeight(hit.x, hit.z); InfOntoJoint(hit);
    if (hypotf(other.x - hit.x, other.z - hit.z) < 10) return;
    (start ? p.a : p.b) = hit; (start ? p.ha : p.hb) = 0; p.join = start ? 1 : 2; p.curve = false;
    Log("infrastructure: the parallel line joined at %.0f %.0f", hit.x, hit.z);
}
static bool InfRouteLeg(V3 A, V3 B, const InfModeDef& M0, std::vector<V3>& out, std::vector<char>& outTun, const std::vector<PathSeg>& roads) {
    const float S = 10;
    InfModeDef M = M0;
    const bool rail = g_infNet == 1;
    if (rail) { M.maxGrade = std::min(M.maxGrade * 0.35f, 0.035f); M.turnW *= 3; }   // trains: gentle grades and curves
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
    // a track cannot cross a road in its bend: the game refuses the rail pieces there, leaving a gap (2026-12-12). Road
    // points where the road turns over 20 deg within 30 m are closed to the rail (12 m round them); straight parts are
    // crossed as before.
    if (rail) for (size_t k = 0; k < roads.size(); ++k) {
        const PathSeg& a = roads[k]; const float ax = a.u2 - a.u1, az = a.v2 - a.v1; float run = 0;
        for (size_t m = k + 1; m < roads.size() && run < 30; ++m) {
            const PathSeg& b = roads[m]; if (fabsf(b.u1 - roads[m - 1].u2) > 0.5f || fabsf(b.v1 - roads[m - 1].v2) > 0.5f) break;
            const float bx = b.u2 - b.u1, bz = b.v2 - b.v1; run += hypotf(bx, bz);
            if (fabsf(atan2f(ax * bz - az * bx, ax * bx + az * bz)) < 0.35f) continue;
            const int ci = (int)lroundf((a.u2 - x0) / sx), cj = (int)lroundf((a.v2 - z0) / sz);
            for (int j = cj - 1; j <= cj + 1; ++j) for (int i = ci - 1; i <= ci + 1; ++i) if (i >= 0 && j >= 0 && i < W && j < H) blk[(size_t)j * W + i] = 1;
            break;
        }
    }
    auto cellOf = [&](V3 p) { int i = std::clamp((int)lroundf((p.x - x0) / sx), 0, W - 1), j = std::clamp((int)lroundf((p.z - z0) / sz), 0, H - 1); return (size_t)j * W + i; };
    size_t s = cellOf(A), g = cellOf(B);
    blk[s] = blk[g] = 0;
    static const int di[16] = { 1, 1, 0, -1, -1, -1, 0, 1, 2, 1, -1, -2, -2, -1, 1, 2 }, dj[16] = { 0, 1, 1, 1, 0, -1, -1, -1, 1, 2, 2, 1, -1, -2, -2, -1 };
    // state = cell x 16 incoming directions (turn penalty needs the direction)
    std::vector<float> dist((size_t)W * H * 16, 1e30f); std::vector<int> from((size_t)W * H * 16, -1);
    std::vector<char> via((size_t)W * H * 16, 0);       // 1 = the state was reached through a tunnel
    // a tunnel from cell c in direction d over k steps: both ends dry, grade within the mode, the ground at least 10 m
    // over the line in its middle part and nowhere under it (a valley would open the tunnel)
    auto tunnelOk = [&](int ci, int cj, int d, int k, float& L) {
        int ni = ci + di[d] * k, nj = cj + dj[d] * k;
        if (ni < 0 || nj < 0 || ni >= W || nj >= H) return false;
        size_t c = (size_t)cj * W + ci, n = (size_t)nj * W + ni;
        if (blk[n] || hgt[c] < kInfWater || hgt[n] < kInfWater) return false;
        L = hypotf(di[d] * k * sx, dj[d] * k * sz);
        if (L < 80 || fabsf(hgt[n] - hgt[c]) / L > M.maxGrade) return false;
        int ns = std::max(2, (int)(L / 10)); float cover = 0;
        for (int q = 1; q < ns; ++q) {
            float t = (float)q / ns; int qi = (int)lroundf(ci + di[d] * k * t), qj = (int)lroundf(cj + dj[d] * k * t);
            float line = hgt[c] + (hgt[n] - hgt[c]) * t, gnd = hgt[(size_t)qj * W + qi];
            if (gnd < line - 1 || gnd < kInfWater) return false;
            if (t * L > 30 && (1 - t) * L > 30) cover = std::max(cover, gnd - line);
        }
        return cover >= 10;
    };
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
                cost += M.turnW * turn * turn * S + (turn > (rail ? 0.8f : 1.6f) ? 1e4f : 0);   // no hairpins sharper than ~90 degrees (rail ~45)
            }
            int ns = (int)(n * 16 + d);
            if (dc + cost < dist[ns]) { dist[ns] = dc + cost; from[ns] = st; via[ns] = 0; q.push({ dc + cost + hEst(ni, nj), ns }); }
            // tunnels start only where the way ahead climbs (keeps the search fast) and go straight on, no turn
            if (g_infTunnelOn && d == din && c != s && grade > M.maxGrade * 0.5f && hgt[n] > hgt[c])
                for (int k = 4; k <= 30; k += 2) {
                    float TL; if (!tunnelOk(ci, cj, d, k, TL)) continue;
                    int ti = ci + di[d] * k, tj = cj + dj[d] * k; size_t tn = (size_t)tj * W + ti; int ts = (int)(tn * 16 + d);
                    float tc = TL * (1 + M.tunnelW);
                    if (dc + tc < dist[ts]) { dist[ts] = dc + tc; from[ts] = st; via[ts] = 1; q.push({ dc + tc + hEst(ti, tj), ts }); }
                }
        }
    }
    if (goal < 0) { Log("infrastructure: no way found (%d x %d cells, %d steps)", W, H, pops); return false; }
    std::vector<size_t> cells; std::vector<char> tun;       // tun[k]: cells[k] was reached through a tunnel
    for (int st = goal; st >= 0; st = from[st]) { cells.push_back((size_t)st / 16); tun.push_back(via[st]); if (from[st] < 0) break; }
    std::reverse(cells.begin(), cells.end()); std::reverse(tun.begin(), tun.end());
    auto P = [&](size_t c) { return V3{ x0 + (c % W) * sx, hgt[c], z0 + (c / W) * sz }; };
    // straighten: from the current point the farthest cell (up to 60 m) whose straight line keeps within 6 m of the
    // cell path, crosses no building and has no grade over the mode's limit by the ground under it
    std::vector<V3> pts{ A }; std::vector<char> pt{ 0 };   // pt[i]: the piece ending at point i is a tunnel
    size_t cur = 0;
    while (cur + 1 < cells.size()) {
        size_t best = cur + 1;
        if (tun[cur + 1]) { pts.push_back(cur + 2 == cells.size() ? B : P(cells[cur + 1])); pt.push_back(1); cur = cur + 1; continue; }
        for (size_t k = cur + 2; k < cells.size(); ++k) {
            if (tun[k]) break;                                   // a tunnel starts at k - 1: the straight piece ends there
            V3 a = cur == 0 ? A : P(cells[cur]), b = k + 1 == cells.size() ? B : P(cells[k]);
            float L = hypotf(b.x - a.x, b.z - a.z);
            if (L > 60) break;
            bool ok = true;
            for (size_t m = cur + 1; m < k && ok; ++m) {        // the cells between stay near the line
                V3 c = P(cells[m]); float t = std::clamp(((c.x - a.x) * (b.x - a.x) + (c.z - a.z) * (b.z - a.z)) / (L * L), 0.0f, 1.0f);
                ok = hypotf(a.x + (b.x - a.x) * t - c.x, a.z + (b.z - a.z) * t - c.z) < 6;
            }
            for (int m = 1; m < 8 && ok; ++m) { float x = a.x + (b.x - a.x) * m / 8, z = a.z + (b.z - a.z) * m / 8; ok = eng::Occupied(x, z) != 1; }
            if (ok && rail && pts.size() >= 2) {            // rail: at most 20 degrees between neighbouring pieces (the game refuses kinks)
                const V3 &p0 = pts[pts.size() - 2], &p1 = pts.back();
                float t = fabsf(remainderf(atan2f(b.z - a.z, b.x - a.x) - atan2f(p1.z - p0.z, p1.x - p0.x), 6.2831853f));
                ok = t < 0.35f;
            }
            if (ok) best = k;
        }
        pts.push_back(best + 1 == cells.size() ? B : P(cells[best])); pt.push_back(0);
        cur = best;
    }
    if (pts.size() > 2 && !pt.back() && !pt[pts.size() - 2] && hypotf(pts.back().x - pts[pts.size() - 2].x, pts.back().z - pts[pts.size() - 2].z) < 10) { pts.erase(pts.end() - 2); pt.erase(pt.end() - 2); }   // a last piece under 10 m
    for (auto& p : pts) p.y = eng::TerrainHeight(p.x, p.z);
    out.insert(out.end(), out.empty() ? pts.begin() : pts.begin() + 1, pts.end());
    outTun.insert(outTun.end(), outTun.empty() ? pt.begin() : pt.begin() + 1, pt.end());
    Log("infrastructure: leg %.0f %.0f -> %.0f %.0f: %d x %d cells, %d steps, %d cells, %d pieces", A.x, A.z, B.x, B.z, W, H, pops, (int)cells.size(), (int)pts.size() - 1);
    return true;
}
static void InfMakeRoute() {
    g_infRoute.clear(); g_infRoute2.clear(); g_infMid.clear(); g_infLen = 0; g_infMaxGrade = 0; g_infRaised = 0; g_infBridges = 0; g_infTunnels = 0; g_infCuts = 0;
    if (g_infPts.size() < 2) return;
    const InfModeDef& M = kInfModes[g_infMode];
    const float gradeLim = (g_infNet == 1) ? std::min(M.maxGrade * 0.35f, 0.035f) : M.maxGrade;   // the grade the straightening may use: a railway's is gentler
    std::vector<PathSeg> roads;
    {   std::vector<std::vector<V3>> L; eng::ListNetLines(0xf7a0, L);
        for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) roads.push_back({ l[k].x, l[k].z, l[k + 1].x, l[k + 1].z }); }
    const bool railNet = g_infNet == 1;
    // junctions: the route's ends moved onto a line of the same network within 40 m
    std::vector<V3> U = g_infPts;
    bool joinStart = false, joinEnd = false; V3 joinStartA{}, joinEndA{};
    g_infJoined = 0; g_infStationList.clear();
    if (g_infJoin) {
        std::vector<std::vector<V3>> NL; eng::ListNetLines(railNet ? 0xf908 : 0xf7a0, NL);
        for (int end = 0; end < 2; ++end) {
            V3* e = end ? &U.back() : &U.front();
            float bd = railNet ? 60.0f : 40.0f; V3 bq{}, bt{}; bool f = false;
            for (auto& l : NL) for (size_t k = 0; k + 1 < l.size(); ++k) {
                PathSeg sg{ l[k].x, l[k].z, l[k + 1].x, l[k + 1].z }; float qu, qv, d = SegDist(sg, e->x, e->z, &qu, &qv);
                float ll = std::max(0.01f, hypotf(sg.u2 - sg.u1, sg.v2 - sg.v1));
                if (railNet) {   // a switch is taken only at a joint of pieces: in the middle of a piece every rail branch
                    // was refused (tests 2026-11-28): the nearest piece end. A road may join anywhere (built from it).
                    if (k != 0 && k + 2 != l.size()) continue;
                    const V3& q = k == 0 ? l[0] : l[k + 1];
                    d = hypotf(q.x - e->x, q.z - e->z); qu = q.x; qv = q.z;
                }
                if (d < bd) { bd = d; bq = { qu, 0, qv }; bt = { (sg.u2 - sg.u1) / ll, 0, (sg.v2 - sg.v1) / ll }; f = true; }
            }
            if (!f) continue;
            if (!railNet && U.size() >= 2) {
                // the road the route reaches first: clicked on the far side of a dual road, the end piece ran into the
                // near one and was refused (in game 2026-12-07)
                const V3 o = end ? U[U.size() - 2] : U[1];
                float first = 1e9f; V3 hit{};
                for (auto& l : NL) for (size_t k = 0; k + 1 < l.size(); ++k) {
                    float t; if (!InfCrossAt(o, bq, l[k], l[k + 1], t) || t >= first) continue;
                    const V3 q{ o.x + (bq.x - o.x) * t, 0, o.z + (bq.z - o.z) * t };
                    const float d = hypotf(q.x - bq.x, q.z - bq.z);
                    if (d > 3 && d < 45) { first = t; hit = q; }
                }
                if (first < 1e8f) bq = hit;
                InfOntoJoint(bq);
            }
            const V3 asked = *e; *e = bq; e->y = eng::TerrainHeight(e->x, e->z); ++g_infJoined;
            Log("infrastructure: route end joined to a %s %.0f m away at %.0f %.0f", railNet ? "track" : "road", bd, e->x, e->z);
            if (railNet && U.size() >= 2) {
                // the branch leaves the track at ~15 degrees (55 m along it, 15 m aside, towards the rest of the route):
                // an end closer than ~12 m to the track was pulled onto it and refused
                const V3& o = end ? U[U.size() - 2] : U[1];
                float ox = o.x - bq.x, oz = o.z - bq.z, sgn = ox * bt.x + oz * bt.z >= 0 ? 1.0f : -1.0f;
                float nx = -bt.z, nz = bt.x, side = ox * nx + oz * nz >= 0 ? 1.0f : -1.0f;
                V3 a{ bq.x + bt.x * sgn * 55 + nx * side * 15, 0, bq.z + bt.z * sgn * 55 + nz * side * 15 }; a.y = eng::TerrainHeight(a.x, a.z);
                // the route must come to the branch from along the track: from aside or behind it turned back on itself (a
                // 127 deg elbow, 2026-12-12) - then no switch, the end stays where it was clicked
                const float wx = o.x - a.x, wz = o.z - a.z, wl = std::max(1.0f, hypotf(wx, wz));
                if ((wx * bt.x + wz * bt.z) * sgn / wl < 0.5f) { *e = asked; --g_infJoined; Log("infrastructure: no switch at %.0f %.0f - the route comes from the side (a sharp turn)", bq.x, bq.z); continue; }
                (end ? joinEndA : joinStartA) = a; (end ? joinEnd : joinStart) = true;
            } else (end ? joinEnd : joinStart) = true;         // road: the end piece itself is the joining piece
        }
    }
    // nodes of the route; kindTo[k]: how node k is reached - 0 routed, 1 one straight piece, 2 through a station
    std::vector<V3> nodes{ U[0] }; std::vector<int> kindTo{ 0 };
    if (joinStart && railNet) { nodes.push_back(joinStartA); kindTo.push_back(1); }
    std::vector<V3> leadIn;      // points whose direction is that of the straight they lead into (bridges, tunnels, stations)
    const auto& stTypes = InfStationTypes();
    if (g_infStationType < 0 && !stTypes.empty()) { g_infStationType = stTypes[0]; for (int t : stTypes) if (catalog::All()[t].id == "rail_station_passanger_small") g_infStationType = t; }
    for (size_t i = 1; i < U.size(); ++i) {
        InfStation st;
        if (railNet && g_infStations && g_infStationType >= 0 && i + 1 < U.size() &&
            InfPlaceStation(g_infStationType, U[i], atan2f(U[i + 1].z - U[i - 1].z, U[i + 1].x - U[i - 1].x), st, g_infParallel)) {
            float dx = st.e2.x - st.e1.x, dz = st.e2.z - st.e1.z, dl = std::max(1.0f, hypotf(dx, dz)); dx /= dl; dz /= dl;
            // the second line into the second track: it comes in from its distance by an S of two arcs, 6 m of length
            // for 1 m of shift (about 19 deg), and runs 20 m straight into the station - the approaches are that long
            float lead = 40;
            if (st.two) {
                const float gap = (st.f1.x - st.e1.x) * -dz + (st.f1.z - st.e1.z) * dx, want = std::max(80.0f, 6 * fabsf(InfPD() - gap)) + 20;
                st.two = g_infParallel && hypotf(U[i].x - U[i - 1].x, U[i].z - U[i - 1].z) > 2 * want + 40 && hypotf(U[i + 1].x - U[i].x, U[i + 1].z - U[i].z) > 2 * want + 40;
                if (st.two) lead = want;
            }
            V3 a1{ st.e1.x - dx * lead, 0, st.e1.z - dz * lead }, a2{ st.e2.x + dx * lead, 0, st.e2.z + dz * lead };
            a1.y = eng::TerrainHeight(a1.x, a1.z); a2.y = eng::TerrainHeight(a2.x, a2.z);
            nodes.push_back(a1); kindTo.push_back(0); nodes.push_back(st.e1); kindTo.push_back(1);
            nodes.push_back(st.e2); kindTo.push_back(2); nodes.push_back(a2); kindTo.push_back(1);
            if (st.two) { st.a1 = a1; st.a2 = a2; leadIn.push_back(a1); leadIn.push_back(a2); }
            g_infStationList.push_back(st);
        } else if (i + 1 == U.size() && joinEnd && railNet) { nodes.push_back(joinEndA); kindTo.push_back(0); nodes.push_back(U[i]); kindTo.push_back(1); }
        else { nodes.push_back(U[i]); kindTo.push_back(0); }
    }
    std::vector<V3> pts; std::vector<char> tunTo, skipTo;
    for (size_t k = 1; k < nodes.size(); ++k) {
        if (kindTo[k] == 0) {
            size_t before = pts.size();
            if (!InfRouteLeg(nodes[k - 1], nodes[k], M, pts, tunTo, roads)) { g_infNote = T("Путь не найден: на пути вода (мосты пока не строятся) или точки окружены зданиями."); return; }
            skipTo.resize(pts.size(), 0);
            // the legs after this one keep off it (user's route 2026-12-01 went out over the river and came back over
            // the same bank and bridge - the second pass lay on the first and was refused): its corridor (the line,
            // and with the parallel line its side too) costs like running along a road; crossing it stays cheap.
            // Not within 40 m of the waypoint the next leg starts from.
            {   const float off[] = { 0.0f, 12.0f, -12.0f, 12.0f + InfPD(), -12.0f - InfPD() };
                const int nOff = g_infParallel ? 5 : 3;
                for (size_t q = before > 0 ? before - 1 : 0; q + 1 < pts.size(); ++q) {
                    const V3 &a = pts[q], &b = pts[q + 1]; float L = hypotf(b.x - a.x, b.z - a.z); if (L < 0.5f) continue;
                    if (hypotf(b.x - nodes[k].x, b.z - nodes[k].z) < 40 || hypotf(a.x - nodes[k].x, a.z - nodes[k].z) < 40) continue;
                    float nx = -(b.z - a.z) / L, nz = (b.x - a.x) / L;
                    for (int o = 0; o < nOff; ++o) roads.push_back({ a.x + nx * off[o], a.z + nz * off[o], b.x + nx * off[o], b.z + nz * off[o] });
                }
            }
        } else {
            if (pts.empty()) { pts.push_back(nodes[k - 1]); tunTo.push_back(0); skipTo.push_back(0); }
            pts.push_back(nodes[k]); tunTo.push_back(0); skipTo.push_back(kindTo[k] == 2);
        }
    }
    // rounded corners (user, 2026-11-29: "sharp pieces", then "small torn pieces"): a corner over 4 deg gets a fillet
    // built as ONE arc piece (curve=true: the game bends the piece to continue the tangent of the piece it starts on -
    // from the tangent point T1 to T2 that is exactly the fillet circle), the straights between stay straight. Rail too:
    // its pieces were all arcs from the previous tangent to the next point, which made S-waves. Tangent points at most
    // 45 % of the neighbouring pieces and 45 m (rail 120 m) from the corner; with a parallel line the radius must leave
    // the inner line a radius of its own (else the inner arc turned into a loop, in-game 2026-11-29). Skipped next to
    // tunnels / stations / joins, over water and where the arc would stand on a building.
    // A bend split over a short piece (two corners < 25 m apart turning the same way) left no room for an arc and stayed
    // two sharp kinks (in game 2026-11-29: 53 and 72 deg): the two corners become one at the crossing of the legs
    // before and after, when that point is near and on free ground - the arc below then rounds it.
    auto mergeCorners = [&]() {
    if (g_infSmooth && pts.size() >= 4) {
        int merged = 0;
        for (size_t i = 1; i + 2 < pts.size();) {
            const V3 &A = pts[i - 1], &B = pts[i], &C = pts[i + 1], &D = pts[i + 2];
            float lbc = hypotf(C.x - B.x, C.z - B.z);
            bool fixedHere = tunTo[i] || tunTo[i + 1] || tunTo[i + 2] || skipTo[i] || skipTo[i + 1] || skipTo[i + 2] || (i == 1 && joinStart) || (i + 3 == pts.size() && joinEnd);
            float d1x = B.x - A.x, d1z = B.z - A.z, d2x = D.x - C.x, d2z = D.z - C.z;
            float cr1 = d1x * (C.z - B.z) - d1z * (C.x - B.x), cr2 = (C.x - B.x) * d2z - (C.z - B.z) * d2x;
            float den = d1x * d2z - d1z * d2x;
            // (2026-12-11, the plan's sharp corner: a 108 deg turn and 112 m later one of 27 deg left half of 112 m for the
            // arc - R 41 m, a kinked parallel line. Corners up to 160 m apart turning the same way become one wide corner
            // at the crossing of the outer legs when that is within 200 m of both and the new legs are free, dry and
            // not steeper than the mode: R about 100 m)
            auto legOk = [&](const V3& U, const V3& W) { const float L = hypotf(W.x - U.x, W.z - U.z); const int n = std::max(2, (int)(L / 10)); float prev = eng::TerrainHeight(U.x, U.z);
                for (int k = 1; k <= n; ++k) { const float x = U.x + (W.x - U.x) * k / n, z = U.z + (W.z - U.z) * k / n, h2 = eng::TerrainHeight(x, z);
                    if (h2 < kInfWater || eng::Occupied(x, z) == 1 || fabsf(h2 - prev) / (L / n) > gradeLim * 1.5f) return false; prev = h2; }
                return true; };
            if (lbc < 160 && !fixedHere && cr1 * cr2 > 0 && fabsf(den) > 1e-4f) {
                float t = ((C.x - A.x) * d2z - (C.z - A.z) * d2x) / den;          // A + t (B - A) = crossing
                V3 X{ A.x + d1x * t, 0, A.z + d1z * t };
                float xb = hypotf(X.x - B.x, X.z - B.z), xc = hypotf(X.x - C.x, X.z - C.z);
                if (t > 1 && xb < 200 && xc < 200 && eng::Occupied(X.x, X.z) != 1 && eng::TerrainHeight(X.x, X.z) >= kInfWater && legOk(A, X) && legOk(X, D)) {
                    X.y = eng::TerrainHeight(X.x, X.z);
                    pts[i] = X; pts.erase(pts.begin() + i + 1); tunTo.erase(tunTo.begin() + i + 1); skipTo.erase(skipTo.begin() + i + 1);
                    ++merged; continue;
                }
            }
            ++i;
        }
        if (merged) Log("infrastructure: %d bends over a short piece merged into one corner", merged);
    }
    };
    mergeCorners();
    // the route search leaves a zigzag of small turns every 50-90 m; with legs that short no arc fits and every turn
    // stayed a kink (user, 2026-11-30: "the highway goes in straight pieces, not turning by degrees - some of it is not
    // even built and joined"). Douglas-Peucker first: a point is dropped when the line without it stays within 6 m and
    // runs on free, dry ground (portals, stations, joins and water points stay).
    if (g_infSmooth && pts.size() >= 3) {
        std::vector<char> keepP(pts.size(), 0); keepP.front() = keepP.back() = 1;
        for (size_t i = 1; i + 1 < pts.size(); ++i)
            if (tunTo[i] || tunTo[i + 1] || skipTo[i] || skipTo[i + 1] || (i == 1 && joinStart) || (i + 2 == pts.size() && joinEnd) || pts[i].y < kInfWater) keepP[i] = 1;
        auto freeChord = [&](const V3& A, const V3& B) {
            float L = hypotf(B.x - A.x, B.z - A.z); int n = std::max(2, (int)(L / 8));
            for (int k = 1; k < n; ++k) { float x = A.x + (B.x - A.x) * k / n, z = A.z + (B.z - A.z) * k / n; if (eng::Occupied(x, z) == 1 || eng::TerrainHeight(x, z) < kInfWater) return false; }
            return true;
        };
        // (user 2026-12-11, two screenshots of a road + track wobbling on straight stretches: the grade was checked bump by
        // bump every 10 m, so on rolling ground no straight passed and the search's meanders stayed. The road is graded
        // anyway - the bed (BuildBed) lays a smooth profile, up to 5 m off the ground - so the grade counts over 60 m, and
        // the ground may stand off the straight profile by the cut / fill the mode puts up with: 2.5 m, 4 m in the
        // modes that do not keep to the relief)
        auto gradeOk = [&](const V3& A, const V3& B) {
            float L = hypotf(B.x - A.x, B.z - A.z); int n = std::max(2, (int)(L / 10));
            if (GetFileAttributesW((GameDir() + L"DistrictPlanner.oldgrade").c_str()) != INVALID_FILE_ATTRIBUTES) {   // test: the former check
                float prev = eng::TerrainHeight(A.x, A.z);
                for (int k = 1; k <= n; ++k) { float h2 = eng::TerrainHeight(A.x + (B.x - A.x) * k / n, A.z + (B.z - A.z) * k / n);
                    if (fabsf(h2 - prev) / (L / n) > gradeLim * 1.2f) return false; prev = h2; }
                return true; }
            std::vector<float> h(n + 1); for (int k = 0; k <= n; ++k) h[k] = eng::TerrainHeight(A.x + (B.x - A.x) * k / n, A.z + (B.z - A.z) * k / n);
            const float step = L / n; const int w = std::max(1, std::min(n, (int)ceilf(60.0f / step)));
            for (int k = 0; k + w <= n; ++k) if (fabsf(h[k + w] - h[k]) / (w * step) > gradeLim * 1.15f) return false;
            const float tol = M.slopeW >= 60 ? 2.5f : 4.0f;
            for (int k = 0; k <= n; ++k) if (fabsf(h[k] - (h[0] + (h[n] - h[0]) * k / n)) > tol) return false;
            return true;
        };
        std::function<void(size_t, size_t)> dp = [&](size_t a, size_t b) {
            if (b <= a + 1) return;
            float dx = pts[b].x - pts[a].x, dz = pts[b].z - pts[a].z, L = std::max(0.01f, hypotf(dx, dz)), worst = -1; size_t wi = a;
            for (size_t i = a + 1; i < b; ++i) {
                float d = keepP[i] ? 1e9f : fabsf((pts[i].x - pts[a].x) * dz - (pts[i].z - pts[a].z) * dx) / L;
                if (d > worst) { worst = d; wi = i; }
            }
            // 35 m (was 15): the search's zigzag of small bends left the road winding and sharp (user, 2026-12-01: "why
            // wriggle so roughly when it could turn slightly and early, straight, at nice angles"); the straight must
            // stay free, dry and within the mode's grade over the ground
            if (worst <= 35.0f && L <= 450 && freeChord(pts[a], pts[b]) && gradeOk(pts[a], pts[b])) return;     // a straight from a to b will do (pieces <= 450 m)
            keepP[wi] = 1; dp(a, wi); dp(wi, b);
        };
        // fixed points split the line first
        size_t a = 0; for (size_t i = 1; i < pts.size(); ++i) if (keepP[i]) { dp(a, i); a = i; }
        std::vector<V3> np; std::vector<char> nt, ns; int dropped = 0;
        for (size_t i = 0; i < pts.size(); ++i) { if (!keepP[i]) { ++dropped; continue; } np.push_back(pts[i]); nt.push_back(tunTo[i]); ns.push_back(skipTo[i]); }
        if (dropped) Log("infrastructure: route simplified (15 m), %zu -> %zu points", pts.size(), np.size());
        pts.swap(np); tunTo.swap(nt); skipTo.swap(ns);
    }
    mergeCorners();   // (the simplification leaves the corners that count: close ones turning the same way become one wide corner)
    // straight-through joints (under 1.7 deg) are dropped so the legs are long straights: the route search leaves a
    // point every 50-90 m and a hairpin found no room for its arc (in game 2026-11-30: a 162 deg turn needed a 210 m
    // tangent, legs were 89 / 57 m - it stayed a spike). Never at a portal / station / join / water, pieces <= 500 m.
    if (g_infSmooth && pts.size() >= 3) {
        int dropped = 0;
        for (size_t i = 1; i + 1 < pts.size();) {
            const V3 &A = pts[i - 1], &B = pts[i], &C = pts[i + 1];
            bool fixedHere = tunTo[i] || tunTo[i + 1] || skipTo[i] || skipTo[i + 1] || (i == 1 && joinStart) || (i + 2 == pts.size() && joinEnd)
                          || A.y < kInfWater || B.y < kInfWater || C.y < kInfWater;
            float t = fabsf(remainderf(atan2f(C.z - B.z, C.x - B.x) - atan2f(B.z - A.z, B.x - A.x), 6.2831853f));
            if (!fixedHere && t < 0.03f && hypotf(C.x - A.x, C.z - A.z) <= 500) {
                pts.erase(pts.begin() + i); tunTo.erase(tunTo.begin() + i); skipTo.erase(skipTo.begin() + i); ++dropped; continue;
            }
            ++i;
        }
        if (dropped) Log("infrastructure: %d straight-through points dropped (longer straights for the arcs)", dropped);
    }
    // corners with no room for a wide arc (user, 2026-12-01: "sharp, jerky corners - turn slightly and early instead"):
    // the arc of the smallest radius needs a tangent of R tan(turn / 2) on both legs; where the legs are shorter the
    // corner's point is dropped - the road runs straight from the point before to the point after - when that straight
    // is free, dry, within the grade and passes within 40 m of the dropped point. Again and again, the sharpest first.
    if (g_infSmooth && !railNet && g_infFillets && pts.size() >= 3) {
        const float Rmin = 30.0f + (g_infParallel ? InfPD() : 0.0f);
        auto freeDry = [&](const V3& A, const V3& B) { float L = hypotf(B.x - A.x, B.z - A.z); int n = std::max(2, (int)(L / 8)); float prev = eng::TerrainHeight(A.x, A.z);
            for (int k = 1; k < n; ++k) { float x = A.x + (B.x - A.x) * k / n, z = A.z + (B.z - A.z) * k / n, hh = eng::TerrainHeight(x, z);
                if (eng::Occupied(x, z) == 1 || hh < kInfWater || fabsf(hh - prev) / (L / n) > M.maxGrade * 1.2f) return false; prev = hh; }
            return true; };
        int cut = 0;
        for (int pass = 0; pass < 60; ++pass) {
            int worstI = -1; float worstR = 1e9f;
            for (size_t i = 1; i + 1 < pts.size(); ++i) {
                bool fixedHere = tunTo[i] || tunTo[i + 1] || skipTo[i] || skipTo[i + 1] || (i == 1 && joinStart) || (i + 2 == pts.size() && joinEnd)
                              || pts[i - 1].y < kInfWater || pts[i].y < kInfWater || pts[i + 1].y < kInfWater;
                if (fixedHere) continue;
                const V3 &A = pts[i - 1], &B = pts[i], &C = pts[i + 1];
                float l1 = hypotf(B.x - A.x, B.z - A.z), l2 = hypotf(C.x - B.x, C.z - B.z);
                float th = fabsf(remainderf(atan2f(C.z - B.z, C.x - B.x) - atan2f(B.z - A.z, B.x - A.x), 6.2831853f));
                if (th < 0.05f) continue;
                float room = std::min(i == 1 ? l1 - 10 : l1 * 0.5f, i + 2 == pts.size() ? l2 - 10 : l2 * 0.5f);
                float Rfit = room / tanf(std::min(th, 3.0f) / 2);
                if (Rfit >= Rmin) continue;
                // the dropped point's distance from the new straight
                float L = std::max(0.01f, hypotf(C.x - A.x, C.z - A.z)), dev = fabsf((B.x - A.x) * (C.z - A.z) - (B.z - A.z) * (C.x - A.x)) / L;
                if (dev > 40 || !freeDry(A, C) || L > 600) continue;
                if (Rfit < worstR) { worstR = Rfit; worstI = (int)i; }
            }
            if (worstI < 0) {
                // two corners turning the same way round a short piece: one corner where the outer legs meet (if that
                // point is near, free and dry), so a single wide arc can take both
                bool mergedPair = false;
                for (size_t i = 1; i + 2 < pts.size() && !mergedPair; ++i) {
                    bool fx = false; for (size_t q = i - 1; q <= i + 2; ++q) fx = fx || pts[q].y < kInfWater || tunTo[q] || skipTo[q];
                    if (fx || (i == 1 && joinStart) || (i + 3 == pts.size() && joinEnd)) continue;
                    const V3 &A = pts[i - 1], &B = pts[i], &C = pts[i + 1], &D = pts[i + 2];
                    float lbc = hypotf(C.x - B.x, C.z - B.z); if (lbc > 120) continue;
                    {   // only where the short piece has no room for the two arcs
                        float thB = fabsf(remainderf(atan2f(C.z - B.z, C.x - B.x) - atan2f(B.z - A.z, B.x - A.x), 6.2831853f));
                        float thC = fabsf(remainderf(atan2f(D.z - C.z, D.x - C.x) - atan2f(C.z - B.z, C.x - B.x), 6.2831853f));
                        if (Rmin * tanf(std::min(thB, 3.0f) / 2) + Rmin * tanf(std::min(thC, 3.0f) / 2) <= lbc) continue; }
                    float d1x = B.x - A.x, d1z = B.z - A.z, d2x = D.x - C.x, d2z = D.z - C.z, den = d1x * d2z - d1z * d2x;
                    float cr1 = d1x * (C.z - B.z) - d1z * (C.x - B.x), cr2 = (C.x - B.x) * d2z - (C.z - B.z) * d2x;
                    if (cr1 * cr2 <= 0 || fabsf(den) < 1e-4f) continue;
                    float t = ((C.x - A.x) * d2z - (C.z - A.z) * d2x) / den; if (t <= 1) continue;
                    V3 X{ A.x + d1x * t, 0, A.z + d1z * t };
                    if (hypotf(X.x - B.x, X.z - B.z) > 120 || hypotf(X.x - C.x, X.z - C.z) > 120 || !freeDry(A, X) || !freeDry(X, D)) continue;
                    X.y = eng::TerrainHeight(X.x, X.z);
                    pts[i] = X; pts.erase(pts.begin() + i + 1); tunTo.erase(tunTo.begin() + i + 1); skipTo.erase(skipTo.begin() + i + 1);
                    mergedPair = true; ++cut;
                }
                if (!mergedPair) break;
                continue;
            }
            pts.erase(pts.begin() + worstI); tunTo.erase(tunTo.begin() + worstI); skipTo.erase(skipTo.begin() + worstI); ++cut;
        }
        if (cut) Log("infrastructure: %d corners without room for a %.0f m arc cut off or merged in pairs", cut, Rmin);
    }
    // the line itself smoothed before the arcs (user, 2026-12-01: "sharp, jerky corners - turn slightly and early, straight,
    // at nice angles"): the path every 25 m, each point pulled half way to the middle of its neighbours, 40 times, like a
    // rope pulled tight - zigzags and sharp bends become even, gentle curves, straights stay straight. A point moves only
    // onto free, dry ground and at most 60 m from the path found; the ends, bridge ends, tunnel portals and stations stay.
    // straight approaches to bridges (user 2026-12-04: "before the bridge a crooked bend - many extra points; lead the
    // road straight, then turn smoothly"): each bridge's line (bank to bank) is carried on 45 m beyond both banks as a
    // fixed point; points nearer the bank on that side are dropped; the smoothing then turns the road before it
    if (g_infSmooth && !g_infFillets && pts.size() >= 4) {      // (rail too: its bridges came off the banks at 30-56 deg - elbows, 2026-12-12)
        auto dryFree = [&](const V3& A, const V3& B) { float L = hypotf(B.x - A.x, B.z - A.z); int n = std::max(2, (int)(L / 5));
            for (int k = 0; k <= n; ++k) { float x = A.x + (B.x - A.x) * k / n, z = A.z + (B.z - A.z) * k / n; if (eng::Occupied(x, z) == 1 || eng::TerrainHeight(x, z) < kInfWater) return false; } return true; };
        int added = 0, found = 0;
        // does going on from lead L to point P turn over ~100 deg (ax, az: the bridge's direction away from the water)?
        auto turnsBack = [&](const V3& L, const V3& P, float ax, float az) { const float x = P.x - L.x, z = P.z - L.z, l = hypotf(x, z); return l > 1 && (x * ax + z * az) / l < -0.2f; };      // (turns up to ~100 deg are rounded at the lead)
        auto droppable = [&](size_t i) { if (pts[i].y < kInfWater || tunTo[i] || skipTo[i] || (i + 1 < pts.size() && (tunTo[i + 1] || skipTo[i + 1]))) return false;
            for (auto* S : { &nodes, &leadIn }) for (auto& q : *S) if (hypotf(q.x - pts[i].x, q.z - pts[i].z) < 0.5f) return false; return true; };
        // a straight leg over water with both ends dry has no points in the water yet (they come with the smoothing):
        // its banks and one water point are put in, so the bridge is seen here
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            const V3 A = pts[i], B = pts[i + 1]; if (A.y < kInfWater || B.y < kInfWater || tunTo[i + 1] || skipTo[i + 1]) continue;
            const float L = hypotf(B.x - A.x, B.z - A.z); if (L < 30) continue;
            const int n = (int)(L / 2); float t0 = -1, t1 = -1;
            for (int k = 1; k < n; ++k) { float t = (float)k / n; if (eng::TerrainHeight(A.x + (B.x - A.x) * t, A.z + (B.z - A.z) * t) < kInfWater) { if (t0 < 0) t0 = t; t1 = t; } }
            if (t0 < 0) continue;
            auto at = [&](float t) { V3 P{ A.x + (B.x - A.x) * t, 0, A.z + (B.z - A.z) * t }; P.y = eng::TerrainHeight(P.x, P.z); return P; };
            const float e = 3.0f / L;
            V3 E0 = at(std::max(0.0f, t0 - e)), W = at((t0 + t1) / 2), E1 = at(std::min(1.0f, t1 + e));
            if (W.y >= kInfWater || E0.y < kInfWater || E1.y < kInfWater) continue;
            pts.insert(pts.begin() + i + 1, { E0, W, E1 }); tunTo.insert(tunTo.begin() + i + 1, 3, 0); skipTo.insert(skipTo.begin() + i + 1, 3, 0);
            ++found; i += 3;
        }
        if (found) Log("infrastructure: %d straight legs over water given their banks", found);
        for (size_t w0 = 1; w0 + 1 < pts.size(); ++w0) {
            if (!(pts[w0].y < kInfWater && pts[w0 - 1].y >= kInfWater)) continue;
            size_t w1 = w0; while (w1 + 1 < pts.size() && pts[w1 + 1].y < kInfWater) ++w1;
            if (w1 + 1 >= pts.size() || tunTo[w0] || skipTo[w0]) continue;
            const size_t ib0 = w0 - 1, ib1 = w1 + 1;
            const V3 B0 = pts[ib0], B1 = pts[ib1]; float dx = B1.x - B0.x, dz = B1.z - B0.z, dl = hypotf(dx, dz); if (dl < 1) continue; dx /= dl; dz /= dl;
            // the lead is 45 m, shorter where the land to the next water (or the route's end) is short: a quarter of it,
            // 15 m at least (two bridges 150 m apart, each with 45 m leads: the turn between them was left so tight that
            // the parallel line's arc fell under 25 m and became a corner, in game 2026-12-04)
            auto landGap = [&](size_t i, int dir) { float g = 0; for (size_t k = i; ; k += dir) { size_t q = k + dir; if (q >= pts.size()) break;
                g += hypotf(pts[q].x - pts[k].x, pts[q].z - pts[k].z); if (pts[q].y < kInfWater || tunTo[q] || skipTo[q]) break; } return g; };
            const float lead1 = std::clamp(landGap(ib1, 1) * 0.25f, 15.0f, 45.0f), lead0 = std::clamp(landGap(ib0, -1) * 0.25f, 15.0f, 45.0f);
            V3 L1{ B1.x + dx * lead1, 0, B1.z + dz * lead1 }; L1.y = eng::TerrainHeight(L1.x, L1.z);
            V3 L0{ B0.x - dx * lead0, 0, B0.z - dz * lead0 }; L0.y = eng::TerrainHeight(L0.x, L0.z);
            auto isLeadPt = [&](const V3& p) { for (auto& l : leadIn) if (hypotf(l.x - p.x, l.z - p.z) < 0.5f) return true; return false; };
            Log("infrastructure: bridge %.0f %.0f -> %.0f %.0f: leads %.0f / %.0f m, approach before %s, after %s", B0.x, B0.z, B1.x, B1.z, lead0, lead1, ib0 >= 1 && dryFree(L0, B0) ? "free" : "blocked", ib1 + 1 < pts.size() && dryFree(B1, L1) ? "free" : "blocked");
            // after the bridge: drop the points within 45 m of the far bank, then the lead-out
            if (ib1 + 1 < pts.size() && dryFree(B1, L1)) {
                size_t e = ib1 + 1; while (e + 1 < pts.size() && (pts[e].x - B1.x) * dx + (pts[e].z - B1.z) * dz < lead1 + 25 && pts[e].y >= kInfWater && !tunTo[e] && !skipTo[e]) ++e;
                // the point the lead-out goes on to: ahead of it, not back (else a U-turn at the lead: 180 deg, 2026-12-12)
                while (e + 1 < pts.size() && turnsBack(L1, pts[e], dx, dz) && droppable(e) && dryFree(L1, pts[e + 1])) ++e;
                if (!turnsBack(L1, pts[e], dx, dz)) {
                pts.erase(pts.begin() + ib1 + 1, pts.begin() + e); tunTo.erase(tunTo.begin() + ib1 + 1, tunTo.begin() + e); skipTo.erase(skipTo.begin() + ib1 + 1, skipTo.begin() + e);
                pts.insert(pts.begin() + ib1 + 1, L1); tunTo.insert(tunTo.begin() + ib1 + 1, 0); skipTo.insert(skipTo.begin() + ib1 + 1, 0);
                leadIn.push_back(L1); ++added;
                }
            }
            // before it: the lead-in, the points within 45 m of the near bank dropped
            if (ib0 >= 1 && dryFree(L0, B0)) {
                size_t s0 = ib0; while (s0 > 1 && (B0.x - pts[s0 - 1].x) * dx + (B0.z - pts[s0 - 1].z) * dz < lead0 + 25 && pts[s0 - 1].y >= kInfWater && !isLeadPt(pts[s0 - 1]) && !tunTo[s0 - 1] && !skipTo[s0 - 1]) --s0;
                while (s0 > 1 && turnsBack(L0, pts[s0 - 1], -dx, -dz) && droppable(s0 - 1) && dryFree(pts[s0 - 2], L0)) --s0;
                if (!turnsBack(L0, pts[s0 - 1], -dx, -dz)) {
                pts.erase(pts.begin() + s0, pts.begin() + ib0); tunTo.erase(tunTo.begin() + s0, tunTo.begin() + ib0); skipTo.erase(skipTo.begin() + s0, skipTo.begin() + ib0);
                pts.insert(pts.begin() + s0, L0); tunTo.insert(tunTo.begin() + s0, 0); skipTo.insert(skipTo.begin() + s0, 0);
                leadIn.push_back(L0); ++added;
                w0 = s0 + 1;   // (indices moved)
                }
            }
            while (w0 + 1 < pts.size() && !(pts[w0].y < kInfWater)) ++w0;
            while (w0 + 1 < pts.size() && pts[w0 + 1].y < kInfWater) ++w0;
        }
        if (added) Log("infrastructure: %d straight bridge approaches (15..45 m on the bridge's line)", added);
    }
    // rail: straight along the tunnel's axis for one piece beyond each portal, the turn only after it. The track turned
    // 27 deg right at the portal: the piece there lost the tunnel's direction or arrived at an angle - not joined
    // (in game 2026-12-08). 23.5 m: under the biarc's 24 m split.
    if (railNet && pts.size() >= 3) {
        const float lead = 23.5f; int added = 0;
        for (size_t e = pts.size() - 1; e >= 1; --e) {
            if (!tunTo[e]) continue;
            size_t s = e; while (s > 1 && tunTo[s - 1]) --s;
            // side +1: beyond the far portal pts[e]; -1: before the near one pts[s - 1]
            for (int side = 1; side >= -1; side -= 2) {
                const size_t P = side > 0 ? e : s - 1, Q = side > 0 ? e - 1 : s;    // portal and the tunnel's point next to it
                const V3 O = pts[P]; float dx = O.x - pts[Q].x, dz = O.z - pts[Q].z; const float dl = hypotf(dx, dz); if (dl < 1) continue; dx /= dl; dz /= dl;
                auto along = [&](size_t i) { return (pts[i].x - O.x) * dx + (pts[i].z - O.z) * dz; };
                auto plain = [&](size_t i) { return i > 0 && i + 1 < pts.size() && !tunTo[i] && !tunTo[i + 1] && !skipTo[i] && !skipTo[i + 1] && pts[i].y >= kInfWater; };
                size_t k = P + side; if (k >= pts.size()) continue;
                while (plain(k) && along(k) < lead + 60) k += side;
                // the first point kept must leave room for the turn: well ahead and at most 45 deg off the axis
                const float a = along(k) - lead, off = fabsf((pts[k].x - O.x) * dz - (pts[k].z - O.z) * dx);
                V3 L{ O.x + dx * lead, 0, O.z + dz * lead }; L.y = eng::TerrainHeight(L.x, L.z);
                bool free = a >= 25 && off <= a;
                const V3 seg[3] = { O, L, pts[k] };
                for (int g = 0; free && g < 2; ++g) for (int q = 0; q <= 20 && free; ++q) {
                    const float x = seg[g].x + (seg[g + 1].x - seg[g].x) * q / 20, z = seg[g].z + (seg[g + 1].z - seg[g].z) * q / 20;
                    free = eng::Occupied(x, z) != 1 && eng::TerrainHeight(x, z) >= kInfWater; }
                if (!free) { Log("infrastructure: no room for a straight at the portal %.0f %.0f (%.0f m ahead, %.0f aside)", O.x, O.z, a + lead, off); continue; }
                const size_t from = side > 0 ? P + 1 : k + 1, to = side > 0 ? k : P;     // dropped: [from, to)
                pts.erase(pts.begin() + from, pts.begin() + to); tunTo.erase(tunTo.begin() + from, tunTo.begin() + to); skipTo.erase(skipTo.begin() + from, skipTo.begin() + to);
                pts.insert(pts.begin() + from, L); tunTo.insert(tunTo.begin() + from, 0); skipTo.insert(skipTo.begin() + from, 0);
                leadIn.push_back(L); ++added;
                if (side < 0) s = k + 3;   // the near portal moved to k + 2
            }
            e = s;      // on with the tunnels before this one
        }
        if (added) Log("infrastructure: %d straight pieces at tunnel portals", added);
    }
    // Corners as one arc each (user 2026-12-05, a picture of the game's own tool: "straight on, then it joins softly
    // at an angle by itself" - the route's turns came out angular and its bridge approaches crooked): every corner of
    // the route over 15 deg (a bridge's lead point too) is replaced by a circular arc tangent to both legs, as wide
    // as the legs allow (half of each, a bridge lead keeping 30 m straight at the bank), up to 250 m radius;
    // the arc's points are held by the smoothing.
    // rail: a corner with no room for its arc stays an elbow, and short opposite turns make the track wriggle. Points are
    // taken out until every corner has room (R 60 m + the parallel distance), where the straight that replaces them is
    // free; the user's points, stations, banks and leads stay.
    if (railNet && g_infSmooth && pts.size() >= 4) {
        const float Rm = 60.0f + (g_infParallel ? InfPD() : 0.0f);
        auto held = [&](size_t i) {
            if (i == 0 || i + 1 >= pts.size() || tunTo[i] || tunTo[i + 1] || skipTo[i] || skipTo[i + 1]) return true;
            if (pts[i - 1].y < kInfWater || pts[i].y < kInfWater || pts[i + 1].y < kInfWater) return true;
            for (auto* S : { &nodes, &leadIn }) for (auto& q : *S) if (hypotf(q.x - pts[i].x, q.z - pts[i].z) < 0.5f) return true;
            return false; };
        auto turn = [&](const V3& a, const V3& b, const V3& c) { return remainderf(atan2f(c.z - b.z, c.x - b.x) - atan2f(b.z - a.z, b.x - a.x), 6.2831853f); };
        auto excess = [&](const V3& a, const V3& b, const V3& c) {      // metres of leg the arc at b lacks
            const float th = std::min(fabsf(turn(a, b, c)), 2.8f); if (th < 0.09f) return 0.0f;
            return std::max(0.0f, Rm * tanf(th / 2) - 0.5f * std::min(hypotf(b.x - a.x, b.z - a.z), hypotf(c.x - b.x, c.z - b.z))); };
        auto freeChord = [&](size_t s0, size_t e0, float aside) {      // may points s0..e0 go?
            for (size_t k = s0; k <= e0; ++k) if (held(k)) return false;
            const V3 A = pts[s0 - 1], B = pts[e0 + 1]; const float dx = B.x - A.x, dz = B.z - A.z, L = hypotf(dx, dz); if (L < 1) return false;
            for (size_t k = s0; k <= e0; ++k) if (fabsf((pts[k].x - A.x) * dz - (pts[k].z - A.z) * dx) / L > aside) return false;
            const int n = std::max(2, (int)(L / 4));
            for (int k = 1; k < n; ++k) { const float t = (float)k / n, x = A.x + dx * t, z = A.z + dz * t, y = eng::TerrainHeight(x, z);
                if (y < kInfWater || eng::Occupied(x, z) == 1 || fabsf(y - (A.y + (B.y - A.y) * t)) > 6) return false; }
            return true; };
        auto drop = [&](size_t s0, size_t e0) {
            pts.erase(pts.begin() + s0, pts.begin() + e0 + 1); tunTo.erase(tunTo.begin() + s0, tunTo.begin() + e0 + 1); skipTo.erase(skipTo.begin() + s0, skipTo.begin() + e0 + 1); };
        int out = 0;
        for (size_t i = 1; i + 1 < pts.size();) {                      // a point twice (under 3 m apart): a turn with no room at all
            if (hypotf(pts[i].x - pts[i - 1].x, pts[i].z - pts[i - 1].z) < 3 && !tunTo[i] && !tunTo[i + 1] && !skipTo[i] && !skipTo[i + 1] && pts[i].y >= kInfWater) { drop(i, i); ++out; } else ++i;
        }
        std::vector<V3> stuck;                                         // corners nothing can help
        for (int it = 0; it < 400 && pts.size() >= 4; ++it) {
            size_t w = 0; float worst = 0.5f;
            for (size_t i = 1; i + 1 < pts.size(); ++i) { const float e = excess(pts[i - 1], pts[i], pts[i + 1]);
                if (e > worst && !std::any_of(stuck.begin(), stuck.end(), [&](const V3& q) { return hypotf(q.x - pts[i].x, q.z - pts[i].z) < 0.5f; })) { worst = e; w = i; } }
            if (!w) break;
            float best = 0.5f; size_t bs = 0, be = 0;
            for (size_t s0 = w > 6 ? w - 6 : 1; s0 <= w + 1 && s0 + 1 < pts.size(); ++s0) for (size_t e0 = s0; e0 < s0 + 8 && e0 + 1 < pts.size(); ++e0) {
                if (!freeChord(s0, e0, 90)) continue;
                float was = 0; for (size_t i = std::max<size_t>(1, s0 - 1); i <= std::min(pts.size() - 2, e0 + 1); ++i) was += excess(pts[i - 1], pts[i], pts[i + 1]);
                float now = 0;
                if (s0 >= 2) now += excess(pts[s0 - 2], pts[s0 - 1], pts[e0 + 1]);
                if (e0 + 2 < pts.size()) now += excess(pts[s0 - 1], pts[e0 + 1], pts[e0 + 2]);
                if (was - now > best) { best = was - now; bs = s0; be = e0; }
            }
            if (bs) { out += (int)(be - bs + 1); drop(bs, be); } else stuck.push_back(pts[w]);
        }
        // S-wriggles: two opposite turns closer than 120 m - one of the two points goes if the line stays within 25 m
        for (bool again = true; again;) {
            again = false;
            for (size_t i = 1; i + 2 < pts.size() && !again; ++i) {
                const float a = turn(pts[i - 1], pts[i], pts[i + 1]), b = turn(pts[i], pts[i + 1], pts[i + 2]);
                if (a * b >= 0 || hypotf(pts[i + 1].x - pts[i].x, pts[i + 1].z - pts[i].z) > 120) continue;
                for (size_t k = i; k <= i + 1; ++k) {
                    if (!freeChord(k, k, 25)) continue;
                    if ((k >= 2 && excess(pts[k - 2], pts[k - 1], pts[k + 1]) > 0.5f) || (k + 2 < pts.size() && excess(pts[k - 1], pts[k + 1], pts[k + 2]) > 0.5f)) continue;
                    drop(k, k); ++out; again = true; break;
                }
            }
        }
        if (out || !stuck.empty()) Log("infrastructure: rail straightened, %d points out, %zu tight corners left", out, stuck.size());
    }
    std::vector<V3> fixPts; g_infTightBanks.clear();
    if (g_infSmooth && !g_infFillets && pts.size() >= 3) {
        auto isLeadP = [&](const V3& p) { for (auto& l : leadIn) if (hypotf(l.x - p.x, l.z - p.z) < 0.5f) return true; return false; };
        auto plain = [&](size_t i) { return pts[i].y >= kInfWater && !tunTo[i] && !skipTo[i]; };
        int arcs = 0, cutCorners = 0;
        std::vector<V3> np{ pts[0] }; std::vector<char> nt{ tunTo[0] }, ns{ skipTo[0] };
        for (size_t i = 1; i + 1 < pts.size(); ++i) {
            const V3 P = np.back(), Q = pts[i], N = pts[i + 1];
            const bool can = plain(i) && plain(i + 1) && P.y >= kInfWater && !(i == 1 && joinStart) && !(i + 2 == pts.size() && joinEnd);
            float l1 = hypotf(Q.x - P.x, Q.z - P.z), l2 = hypotf(N.x - Q.x, N.z - Q.z);
            float th = 0; if (l1 > 1 && l2 > 1) th = fabsf(remainderf(atan2f(N.z - Q.z, N.x - Q.x) - atan2f(Q.z - P.z, Q.x - P.x), 6.2831853f));
            if (th >= 0.26f && GetFileAttributesW((GameDir() + L"DistrictPlanner.cornerlog").c_str()) != INVALID_FILE_ATTRIBUTES) Log("corner candidate %.0f %.0f turn %.0f deg, legs %.0f / %.0f m", Q.x, Q.z, th * 57.3f, l1, l2);
            if (!can && th >= 0.26f) Log("infrastructure: corner at %.0f %.0f (turn %.0f deg) not rounded: %s", Q.x, Q.z, th * 57.3f, (i == 1 && joinStart) || (i + 2 == pts.size() && joinEnd) ? "next to a join with the own network" : "water / tunnel / station next to it");
            if (!can || th < 0.26f || th > 2.9f) { np.push_back(Q); nt.push_back(tunTo[i]); ns.push_back(skipTo[i]); continue; }
            // room on each leg: half of it; the bridge side of a lead keeps 10 m straight; a leg ending in water / a
            // bridge bank keeps its full straight there
            const bool leadQ = isLeadP(Q);
            // (a lead keeps 30 m straight at the bank - the side-by-side bridges may grow into it; where that leaves a
            // tight turn, 10 m: three corners at bridges stayed angular, 2026-12-05)
            const float tn = tanf(th / 2); float T = 0, R = 0;
            for (float keep : { 30.0f, 10.0f }) {
                float r1 = l1 * 0.5f, r2 = l2 * 0.5f;
                if (leadQ && i + 2 < pts.size() && pts[i + 2].y < kInfWater) r2 = std::max(0.0f, l2 - keep);   // (a lead before a bridge: N is its bank)
                if (leadQ && i >= 2 && pts[i - 2].y < kInfWater) r1 = std::max(0.0f, l1 - keep);              // (a lead after a bridge: P is its bank)
                T = std::min({ r1, r2, 250 * tn }); R = T / tn;
                if (!leadQ || R >= 60) break;
                // the tight turn takes the bank's straight: that crossing's bridges stay where they are (made longer
                // side by side, a bridge ran over the arc - refused)
                if (i + 2 < pts.size() && pts[i + 2].y < kInfWater) g_infTightBanks.push_back(N);
                if (i >= 2 && pts[i - 2].y < kInfWater) g_infTightBanks.push_back(P);
            }
            // The radius floor: 30 m, and with a parallel line the main arc must leave the inner line 15 m plus a margin
            // (a main arc under 15 + D was made straight later - a kink - and the inner line crossed the main one: the
            // broken double roads of 2026-12-11). A corner without room for it is cut instead of left sharp: the road
            // runs from the point before to the point after when that is free, dry and passes within 40 m of the corner.
            const float Rfloor = railNet ? 35.0f + (g_infParallel ? InfPD() : 0.0f) : std::max(30.0f, g_infParallel ? 17.0f + InfPD() : 0.0f);   // (rail: its own least radius - 35 m, the game took 20 m - and the inner track keeps it too)
            if (R < Rfloor || T < 8) {
                const float cx2 = N.x - P.x, cz2 = N.z - P.z, cl2 = hypotf(cx2, cz2);
                bool cut = false;
                if (cl2 > 1 && !leadQ && fabsf((Q.x - P.x) * cz2 - (Q.z - P.z) * cx2) / cl2 <= 40.0f) {
                    cut = true;
                    const int nn = std::max(2, (int)(cl2 / 8));
                    for (int k2 = 1; k2 < nn && cut; ++k2) { const float x = P.x + cx2 * k2 / nn, z = P.z + cz2 * k2 / nn;
                        if (eng::Occupied(x, z) == 1 || eng::TerrainHeight(x, z) < kInfWater) cut = false; }
                }
                if (cut) { ++cutCorners; continue; }
                if (!(railNet && R >= 28.0f && T >= 8)) {      // (rail with less room than the floor: an arc of 28 m and more is still made - the game took 25 m beside a track 5 m aside - a sharp elbow is worse)
                Log("infrastructure: corner at %.0f %.0f (turn %.0f deg): room for R %.0f m only (needs %.0f), legs %.0f / %.0f m - stays sharp", Q.x, Q.z, th * 57.3f, R, Rfloor, l1, l2);
                np.push_back(Q); nt.push_back(tunTo[i]); ns.push_back(skipTo[i]); continue;
                }
            }
            const float ux = (Q.x - P.x) / l1, uz = (Q.z - P.z) / l1, vx = (N.x - Q.x) / l2, vz = (N.z - Q.z) / l2;
            const V3 S{ Q.x - ux * T, 0, Q.z - uz * T }, E{ Q.x + vx * T, 0, Q.z + vz * T };
            const float sg = ux * vz - uz * vx > 0 ? 1.0f : -1.0f;
            const float ox = S.x - uz * R * sg, oz = S.z + ux * R * sg, a0 = atan2f(S.z - oz, S.x - ox);
            const int na = std::max(2, (int)ceilf(th * R / 25));
            bool ok = true; std::vector<V3> arc{ S };
            for (int k = 1; k <= na; ++k) { float an = a0 + sg * th * k / na; arc.push_back({ ox + cosf(an) * R, 0, oz + sinf(an) * R }); }
            arc.back() = E;
            for (auto& w : arc) { w.y = eng::TerrainHeight(w.x, w.z); if (w.y < kInfWater || eng::Occupied(w.x, w.z) == 1) ok = false; }
            if (!ok) { Log("infrastructure: corner at %.0f %.0f (turn %.0f deg, R %.0f m): no arc - water or a building on it", Q.x, Q.z, th * 57.3f, R); np.push_back(Q); nt.push_back(tunTo[i]); ns.push_back(skipTo[i]); continue; }
            if (hypotf(S.x - P.x, S.z - P.z) < 1) arc.erase(arc.begin());
            for (auto& w : arc) { np.push_back(w); nt.push_back(0); ns.push_back(0); fixPts.push_back(w); }
            if (leadQ) leadIn.push_back(E);   // (the arc's end on the bridge line is the new lead point)
            ++arcs;
        }
        np.push_back(pts.back()); nt.push_back(tunTo.back()); ns.push_back(skipTo.back());
        if (arcs || cutCorners) { Log("infrastructure: %d corners made one arc each, %d with no room cut (%zu -> %zu points)", arcs, cutCorners, pts.size(), np.size()); pts.swap(np); tunTo.swap(nt); skipTo.swap(ns); }
    }
    auto isLead = [&](const V3& p) { for (auto& l : leadIn) if (hypotf(l.x - p.x, l.z - p.z) < 0.5f) return true; return false; };
    if (g_infSmooth && !g_infFillets && pts.size() >= 3) {
        std::vector<V3> q; std::vector<char> fx, qt, qs;
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            const V3 &A = pts[i], &B = pts[i + 1];
            const bool fixArc = [&] { for (auto& f : fixPts) if (hypotf(f.x - A.x, f.z - A.z) < 0.5f) return true; return false; }();
            bool fixA = i == 0 || isLead(A) || fixArc || tunTo[i] || skipTo[i] || (i + 1 < pts.size() && (tunTo[i + 1] || skipTo[i + 1])) || A.y < kInfWater || (i > 0 && pts[i - 1].y < kInfWater) || B.y < kInfWater || (i == 1 && joinStart);
            q.push_back(A); fx.push_back(fixA); qt.push_back(tunTo[i]); qs.push_back(skipTo[i]);
            bool plain = !tunTo[i + 1] && !skipTo[i + 1] && A.y >= kInfWater && B.y >= kInfWater;
            float L = hypotf(B.x - A.x, B.z - A.z); int n = plain ? (int)(L / 25) : 0;
            for (int k = 1; k < n; ++k) { V3 P{ A.x + (B.x - A.x) * k / n, 0, A.z + (B.z - A.z) * k / n }; P.y = eng::TerrainHeight(P.x, P.z);
                q.push_back(P); fx.push_back(0); qt.push_back(0); qs.push_back(0); }
        }
        q.push_back(pts.back()); fx.push_back(1); qt.push_back(tunTo.back()); qs.push_back(skipTo.back());
        if (joinEnd && q.size() >= 2) fx[q.size() - 2] = 1;
        const std::vector<V3> q0 = q; int moved = 0;
        for (int it = 0; it < 40; ++it) {   // (55..120 passes / 75..120 m: smoother, but a parallel arc ran round a 50 m circle and blocked the line - see docs/lessons.md)   // (40: still wavy - user 2026-12-04 "crooked, askew"; 120 / 120 m: the parallel line fell into 10 m pieces - refused)
            for (size_t i = 1; i + 1 < q.size(); ++i) {
                if (fx[i]) continue;
                V3 m{ (q[i - 1].x + q[i + 1].x) / 2, 0, (q[i - 1].z + q[i + 1].z) / 2 };
                V3 nP{ q[i].x + (m.x - q[i].x) * 0.5f, 0, q[i].z + (m.z - q[i].z) * 0.5f };
                if (hypotf(nP.x - q0[i].x, nP.z - q0[i].z) > 60) continue;
                if (eng::Occupied(nP.x, nP.z) == 1) continue;
                nP.y = eng::TerrainHeight(nP.x, nP.z); if (nP.y < kInfWater) continue;
                if (hypotf(nP.x - q[i].x, nP.z - q[i].z) > 0.05f) ++moved;
                q[i] = nP;
            }
        }
        // straight-through points dropped again (under 1.5 deg), pieces up to 150 m
        std::vector<V3> np{ q[0] }; std::vector<char> nt{ qt[0] }, ns{ qs[0] };
        for (size_t i = 1; i + 1 < q.size(); ++i) {
            const V3 &A = np.back(), &B = q[i], &C = q[i + 1];
            float t = fabsf(remainderf(atan2f(C.z - B.z, C.x - B.x) - atan2f(B.z - A.z, B.x - A.x), 6.2831853f));
            if (!fx[i] && t < 0.026f && hypotf(C.x - A.x, C.z - A.z) < 150) continue;
            np.push_back(B); nt.push_back(qt[i]); ns.push_back(qs[i]);
        }
        np.push_back(q.back()); nt.push_back(qt.back()); ns.push_back(qs.back());
        Log("infrastructure: line smoothed - %zu -> %zu points (every 25 m, pulled tight 40 times), %zu after the straights", pts.size(), q.size(), np.size());
        pts.swap(np); tunTo.swap(nt); skipTo.swap(ns);
        // Between a bridge's lead-out and the next bridge's lead-in the smoothing came into the lead at the wrong heading
        // (-52 deg against the bridge's -115): a 63 deg corner at the lead point (in game 2026-12-04). There the line is
        // laid out as the user draws it: straight on along the first bridge, one arc, straight on into the second -
        // the arc tangent to both bridge lines, as wide as the shorter tangent allows.
        int fillets = 0;
        for (size_t i = 1; i + 2 < pts.size(); ++i) {
            if (!isLead(pts[i])) continue;
            size_t j = i + 1; while (j + 1 < pts.size() && !isLead(pts[j]) && !tunTo[j] && !skipTo[j] && pts[j].y >= kInfWater) ++j;
            if (j + 1 >= pts.size() || !isLead(pts[j]) || j == i) continue;
            const V3 A = pts[i], B = pts[j];
            float ux = A.x - pts[i - 1].x, uz = A.z - pts[i - 1].z, ul = hypotf(ux, uz), vx = pts[j + 1].x - B.x, vz = pts[j + 1].z - B.z, vl = hypotf(vx, vz);
            if (ul < 1 || vl < 1) continue; ux /= ul; uz /= ul; vx /= vl; vz /= vl;
            const float den = ux * vz - uz * vx;   // A + u t = B - v w
            if (fabsf(den) < 0.05f) continue;
            const float bx = B.x - A.x, bz = B.z - A.z, t = (bx * vz - bz * vx) / den, w = (ux * bz - uz * bx) / den;
            const float th = acosf(std::clamp(ux * vx + uz * vz, -1.0f, 1.0f)), T = std::min(t, w), R = T / tanf(th / 2);
            Log("infrastructure: leads %.0f %.0f -> %.0f %.0f: tangents %.0f / %.0f m, turn %.0f deg, arc R %.0f m", A.x, A.z, B.x, B.z, t, w, th * 57.3f, R);
            if (t <= 0 || w <= 0) continue;
            if (R < 40 + (g_infParallel ? InfPD() : 0.0f)) continue;
            const V3 C{ A.x + ux * t, 0, A.z + uz * t };
            const V3 S{ C.x - ux * T, 0, C.z - uz * T }, E{ C.x + vx * T, 0, C.z + vz * T };
            const float sg = den > 0 ? 1.0f : -1.0f;   // turning left (+) or right
            const V3 O{ S.x - uz * R * sg, 0, S.z + ux * R * sg };
            std::vector<V3> np2;
            if (hypotf(S.x - A.x, S.z - A.z) > 2) np2.push_back(S);
            const float a0 = atan2f(S.z - O.z, S.x - O.x); const int na = std::max(2, (int)ceilf(th * R / 45));   // (pieces over 28 m: the biarc split leaves them over 14 m)
            for (int k = 1; k <= na; ++k) { float an = a0 + sg * th * k / na; np2.push_back({ O.x + cosf(an) * R, 0, O.z + sinf(an) * R }); }
            if (hypotf(E.x - B.x, E.z - B.z) <= 2) np2.pop_back();
            bool ok = true;
            std::vector<V3> chk{ A }; chk.insert(chk.end(), np2.begin(), np2.end()); chk.push_back(B);
            for (size_t k = 0; k + 1 < chk.size() && ok; ++k) for (int s2 = 0; s2 <= 8 && ok; ++s2) {
                float x = chk[k].x + (chk[k + 1].x - chk[k].x) * s2 / 8, z = chk[k].z + (chk[k + 1].z - chk[k].z) * s2 / 8;
                ok = eng::Occupied(x, z) != 1 && eng::TerrainHeight(x, z) >= kInfWater; }
            if (!ok) continue;
            for (auto& P : np2) P.y = eng::TerrainHeight(P.x, P.z);
            pts.erase(pts.begin() + i + 1, pts.begin() + j); tunTo.erase(tunTo.begin() + i + 1, tunTo.begin() + j); skipTo.erase(skipTo.begin() + i + 1, skipTo.begin() + j);
            pts.insert(pts.begin() + i + 1, np2.begin(), np2.end()); tunTo.insert(tunTo.begin() + i + 1, np2.size(), 0); skipTo.insert(skipTo.begin() + i + 1, np2.size(), 0);
            Log("infrastructure: between bridges %.0f %.0f -> %.0f %.0f: straight, one arc of R %.0f m (%.0f deg), straight", A.x, A.z, B.x, B.z, R, th * 57.3f);
            ++fillets; i += np2.size();
        }
        (void)fillets;
    }
    std::vector<char> curveTo(pts.size(), 0);                // curveTo[i]: the piece ending at point i is an arc
    // Roads are smoothed like the rail below since 2026-12-01 (user: "crooked, in little pieces, the softness / angle /
    // azimuth of the game's own road tool not used"): the fillets here left 7 of 12 corners sharp ("no room") and the
    // rest straight pieces with kinks. g_infFillets brings the old way back (debug).
    const bool smoothRoad = g_infSmooth && (railNet || !g_infFillets);   // (rail too: its pieces are arcs continuing each other, the plan shows them as they are built - the biarcs alone left the plan as chords with kinks, 2026-12-12)
    if (g_infSmooth && !railNet && g_infFillets && pts.size() >= 3) {
        std::vector<V3> np{ pts[0] }; std::vector<char> nt{ tunTo[0] }, ns{ skipTo[0] }, nc{ 0 };
        int rounded = 0;
        // wide arcs (2026-12-01): a tangent up to 180 m from the corner and a radius of 30 m at least (plus the parallel
        // line) - the 45 m tangent gave tight, jerky corners
        const float maxT = railNet ? 120.0f : 180.0f;
        const float minR = (railNet ? 60.0f : 30.0f) + (g_infParallel ? InfPD() : 0.0f);
        // the straight left between two arcs (or after an unrounded point): 10 m pieces there were refused by the game
        // and the next arc, starting on nothing, bent the wrong way - the rest of the run was refused (in game
        // 2026-11-29, 63 of 258 commits); arcs under 14 m were refused the same way
        const float kMinStraight = 18.0f;
        // a hairpin (user, 2026-11-30: the highway turned back at a point as a sharp spike and the parallel line made a
        // loop there - "make a proper turn"): corners up to 169 deg are rounded too; such an arc is long, its tangent
        // may reach far up the legs, and it is built as several arc pieces of at most 40 deg each
        const float kMaxTurn = 2.95f;
        for (size_t i = 1; i + 1 < pts.size(); ++i) {
            V3 P0 = np.back(); const V3 P1 = pts[i], P2 = pts[i + 1];
            float l1 = hypotf(P1.x - P0.x, P1.z - P0.z), l2 = hypotf(P2.x - P1.x, P2.z - P1.z);
            float th = (l1 > 1 && l2 > 1) ? fabsf(remainderf(atan2f(P2.z - P1.z, P2.x - P1.x) - atan2f(P1.z - P0.z, P1.x - P0.x), 6.2831853f)) : 0;
            // a corner short of room on its incoming leg takes the straight before it too when the point between is a
            // straight-through joint (under 2 deg, not rounded, not at a portal / station / water): one longer piece
            while (np.size() >= 2 && !nc.back() && !nt.back() && !ns.back() && th > 0.05f && th < kMaxTurn) {
                const float minRh = th > 1.6f ? std::max(minR, 25.0f + (g_infParallel ? InfPD() : 0.0f)) : minR;
                float need = std::max(minRh * tanf(th / 2), 7.0f);
                if (l1 - kMinStraight >= need) break;
                const V3& Q = np[np.size() - 2];
                float a1 = atan2f(P0.z - Q.z, P0.x - Q.x), a2 = atan2f(P1.z - P0.z, P1.x - P0.x);
                // a hairpin also takes in a small kink (up to 20 deg) before it when the new straight runs on free ground
                const float kinkMax = th > 1.6f ? 0.35f : 0.035f;
                bool freeLine = true;
                if (th > 1.6f) for (int s2 = 1; s2 < 16 && freeLine; ++s2) { float x = Q.x + (P1.x - Q.x) * s2 / 16, z = Q.z + (P1.z - Q.z) * s2 / 16; freeLine = eng::Occupied(x, z) != 1 && eng::TerrainHeight(x, z) >= kInfWater; }
                if (!freeLine || fabsf(remainderf(a2 - a1, 6.2831853f)) > kinkMax || hypotf(P1.x - Q.x, P1.z - Q.z) > (th > 1.6f ? 600.0f : 120.0f) || P0.y < kInfWater) break;
                np.pop_back(); nt.pop_back(); ns.pop_back(); nc.pop_back();
                P0 = np.back(); l1 = hypotf(P1.x - P0.x, P1.z - P0.z);
                th = fabsf(remainderf(atan2f(P2.z - P1.z, P2.x - P1.x) - atan2f(P1.z - P0.z, P1.x - P0.x), 6.2831853f));
            }
            bool fixed = tunTo[i] || tunTo[i + 1] || skipTo[i] || skipTo[i + 1] || (i == 1 && joinStart) || (i + 2 == pts.size() && joinEnd)
                      || P0.y < kInfWater || P1.y < kInfWater || P2.y < kInfWater;
            // after an arc the leg into P1 starts at its end point: the straight left between the two arcs must stay a
            // buildable piece (>= 10 m). Every corner after an arc used to stay sharp - every second bend of a winding
            // highway was a kink (user, 2026-11-29: "the turns are still not smooth in places")
            // room on the legs: the incoming leg keeps a buildable straight (>= 10 m) behind whatever came before; the
            // outgoing one leaves the next corner what its smallest arc needs plus 10 m (a fixed 45 % of each leg kept
            // 45..72 deg corners of a highway sharp: radius 34 m did not fit, in game 2026-11-29)
            const float room1 = l1 - kMinStraight;
            float thN = 0;
            if (i + 2 < pts.size()) { const V3& P3 = pts[i + 2]; thN = fabsf(remainderf(atan2f(P3.z - P2.z, P3.x - P2.x) - atan2f(P2.z - P1.z, P2.x - P1.x), 6.2831853f)); }
            const float room2 = std::max(0.45f * l2, l2 - kMinStraight - (thN > 0.012f && thN < kMaxTurn ? std::max(minR * tanf(thN / 2), 7.0f) : 0.0f));
            // a hairpin: the inner parallel arc of 14 m radius was refused (in game 2026-11-30), it keeps 25 m or more
            const float minRc = th > 1.6f ? std::max(minR, 25.0f + (g_infParallel ? InfPD() : 0.0f)) : minR;
            const float maxTc = th > 1.6f ? std::max(maxT, minRc * tanf(th / 2) * 1.05f) : maxT;   // a hairpin needs a longer tangent
            float tl = std::min({ room1, room2, maxTc });
            float R = th > 0.01f ? tl / tanf(th / 2) : 0;
            if (R < minRc && th > 0.01f) { R = minRc; tl = R * tanf(th / 2); }     // tighter is not allowed
            bool fits = tl <= room1 + 0.01f && tl <= room2 + 0.01f && tl <= maxTc + 0.01f;
            // even a slight bend (from ~0.7 deg) is an arc: a 2-4 deg kink between two straights shows on a wide road
            if ((fixed || th > kMaxTurn || !fits || R * th < 14 || tl < 7) && th > 0.017f)
                Log("infrastructure: corner %d of %.0f deg kept sharp: legs %.1f / %.1f m, tangent %.1f m, radius %.0f m%s%s", (int)i, th * 57.3f, l1, l2, tl, R, fixed ? ", fixed" : "", fits ? "" : ", no room");
            if (fixed || th < 0.012f || th > kMaxTurn || !fits || R * th < 14 || tl < 7) { np.push_back(P1); nt.push_back(tunTo[i]); ns.push_back(skipTo[i]); nc.push_back(0); continue; }
            float ux = (P1.x - P0.x) / l1, uz = (P1.z - P0.z) / l1, vx = (P2.x - P1.x) / l2, vz = (P2.z - P1.z) / l2;
            V3 T1{ P1.x - ux * tl, 0, P1.z - uz * tl }, T2{ P1.x + vx * tl, 0, P1.z + vz * tl };
            T1.y = eng::TerrainHeight(T1.x, T1.z); T2.y = eng::TerrainHeight(T2.x, T2.z);
            float side = ux * vz - uz * vx >= 0 ? 1.0f : -1.0f;
            float cx = T1.x - uz * side * R, cz = T1.z + ux * side * R, a0 = atan2f(T1.z - cz, T1.x - cx);
            bool ok = true;
            const int chk = std::max(8, (int)(th / 0.1f));
            for (int m = 1; m < chk && ok; ++m) {
                float a = a0 + side * th * m / chk, x = cx + R * cosf(a), z = cz + R * sinf(a);
                ok = eng::Occupied(x, z) != 1 && eng::TerrainHeight(x, z) >= kInfWater;
            }
            if (!ok) { np.push_back(P1); nt.push_back(tunTo[i]); ns.push_back(skipTo[i]); nc.push_back(0); continue; }
            np.push_back(T1); nt.push_back(0); ns.push_back(0); nc.push_back(0);
            // each arc piece at most 40 deg, but the inner parallel arc keeps pieces of 10 m or more (shorter ones are refused)
            const float rIn = g_infParallel ? R - InfPD() : R;
            const int parts = std::max(1, std::min((int)ceilf(th / 0.7f), (int)floorf(th * rIn / 10.0f)));
            for (int m = 1; m < parts; ++m) {
                float a = a0 + side * th * m / parts; V3 q{ cx + R * cosf(a), 0, cz + R * sinf(a) }; q.y = eng::TerrainHeight(q.x, q.z);
                np.push_back(q); nt.push_back(0); ns.push_back(0); nc.push_back(1);
            }
            np.push_back(T2); nt.push_back(0); ns.push_back(0); nc.push_back(1);
            if (parts > 1) Log("infrastructure: corner %d of %.0f deg - arc of radius %.0f m in %d pieces", (int)i, th * 57.3f, R, parts);
            ++rounded;
        }
        np.push_back(pts.back()); nt.push_back(tunTo.back()); ns.push_back(skipTo.back()); nc.push_back(0);
        // straights left under 10 m between two arcs: the shared point dropped only if neither side is an arc
        for (size_t i = 1; i + 1 < np.size();) {
            if (!nt[i] && !nt[i + 1] && !ns[i] && !ns[i + 1] && !nc[i] && !nc[i + 1] && hypotf(np[i].x - np[i - 1].x, np[i].z - np[i - 1].z) < 10) { np.erase(np.begin() + i); nt.erase(nt.begin() + i); ns.erase(ns.begin() + i); nc.erase(nc.begin() + i); }
            else ++i;
        }
        {   // check: kinks left between two straight pieces (an arc continues its tangent, so only straight-straight joints count)
            int kinks = 0; float worst = 0;
            for (size_t i = 1; i + 1 < np.size(); ++i) {
                if (nc[i] || nc[i + 1]) continue;
                float a1 = atan2f(np[i].z - np[i - 1].z, np[i].x - np[i - 1].x), a2 = atan2f(np[i + 1].z - np[i].z, np[i + 1].x - np[i].x);
                float k = fabsf(remainderf(a2 - a1, 6.2831853f)) * 57.29578f;
                if (k > 1.0f) ++kinks;
                worst = std::max(worst, k);
            }
            Log("infrastructure: %d corners rounded with arc pieces, %zu -> %zu points; straight joints bent over 1 deg: %d, worst %.1f deg", rounded, pts.size(), np.size(), kinks, worst);
        }
        pts.swap(np); tunTo.swap(nt); skipTo.swap(ns); curveTo.swap(nc);
    }
    // rail (user, 2026-11-29: "crooked, in torn little pieces", loops and rings in the parallel track): every rail piece is
    // built as an arc continuing the tangent of the piece it starts on, so a chord that leaves at an angle bends the
    // track and the error grows piece by piece (S-waves, loops). Now each point gets a direction (the mean of its two
    // chords; next to a tunnel / station piece and at the second point the direction of that straight) and each piece
    // becomes a biarc - two arcs meeting at J, the second ending exactly in the next point's direction - so the error
    // never carries on. tanAt keeps the direction of every point for the parallel track (offset along the normal =
    // concentric arcs).
    std::vector<V3> tanAt;
    if ((railNet || smoothRoad) && pts.size() >= 2) {
        const size_t n = pts.size();
        auto dirOf = [&](size_t a, size_t b) { float dx = pts[b].x - pts[a].x, dz = pts[b].z - pts[a].z, l = std::max(0.01f, hypotf(dx, dz)); return V3{ dx / l, 0, dz / l }; };
        auto rigid = [&](size_t i) { return i >= 1 && i < n && (tunTo[i] || skipTo[i] || pts[i].y < kInfWater || pts[i - 1].y < kInfWater); };   // piece ending at i
        std::vector<V3> tg(n);
        for (size_t i = 0; i < n; ++i) {
            if (i == 0) tg[i] = dirOf(0, 1);
            else if (i + 1 == n) tg[i] = dirOf(n - 2, n - 1);
            else if (pts[i].y >= kInfWater && pts[i - 1].y < kInfWater && !tunTo[i] && !skipTo[i]) {   // a bridge's far end
                // the bridge is built straight from bank to bank (the points in the water are dropped): the road leaves
                // in the bridge's own direction, not the last water point's (user, 2026-12-01: "a small bend at the ends
                // of the bridges")
                size_t k = i - 1; while (k > 0 && pts[k].y < kInfWater) --k; tg[i] = dirOf(k, i);
            }
            else if (pts[i].y >= kInfWater && pts[i + 1].y < kInfWater && !tunTo[i + 1] && !skipTo[i + 1]) {   // a bridge's near end
                size_t k = i + 1; while (k + 1 < n && pts[k].y < kInfWater) ++k; tg[i] = dirOf(i, k);
            }
            else if (isLead(pts[i])) tg[i] = i + 2 < n && (pts[i + 2].y < kInfWater || tunTo[i + 2] || skipTo[i + 2]) ? dirOf(i, i + 1) : dirOf(i - 1, i);   // a bridge / tunnel / station approach: on its line
            else if (rigid(i)) tg[i] = dirOf(i - 1, i);
            else if (rigid(i + 1)) tg[i] = dirOf(i, i + 1);
            else if (i == 1) tg[i] = dirOf(0, 1);              // the first piece starts on nothing: it stays straight
            else { V3 a = dirOf(i - 1, i), b = dirOf(i, i + 1); float l = hypotf(a.x + b.x, a.z + b.z); tg[i] = l > 0.01f ? V3{ (a.x + b.x) / l, 0, (a.z + b.z) / l } : b; }
        }
        std::vector<V3> np{ pts[0] }, nTan{ tg[0] }; std::vector<char> nt{ tunTo[0] }, ns{ skipTo[0] }, nc{ 0 };
        int split = 0;
        for (size_t i = 0; i + 1 < n; ++i) {
            const V3 &P0 = pts[i], &P1 = pts[i + 1]; const V3 &t0 = tg[i], &t1 = tg[i + 1];
            float vx = P1.x - P0.x, vz = P1.z - P0.z, vv = vx * vx + vz * vz;
            float tx = t0.x + t1.x, tz = t0.z + t1.z, b = vx * tx + vz * tz, a = 2 * (t0.x * t1.x + t0.z * t1.z) - 2;
            float d = fabsf(a) < 1e-5f ? (b > 1e-4f ? vv / (2 * b) : -1) : (b - sqrtf(std::max(0.0f, b * b - a * vv))) / a;
            bool canSplit = !rigid(i + 1) && vv > 24 * 24 && d > 0 && d < sqrtf(vv);
            if (canSplit) {
                V3 Q0{ P0.x + t0.x * d, 0, P0.z + t0.z * d }, Q1{ P1.x - t1.x * d, 0, P1.z - t1.z * d };
                V3 J{ (Q0.x + Q1.x) / 2, 0, (Q0.z + Q1.z) / 2 }; J.y = eng::TerrainHeight(J.x, J.z);
                float jx = Q1.x - Q0.x, jz = Q1.z - Q0.z, jl = hypotf(jx, jz);
                V3 tJ = jl > 0.01f ? V3{ jx / jl, 0, jz / jl } : t0;
                if (J.y >= kInfWater && eng::Occupied(J.x, J.z) != 1) { np.push_back(J); nTan.push_back(tJ); nt.push_back(0); ns.push_back(0); nc.push_back(0); ++split; }
            }
            np.push_back(P1); nTan.push_back(t1); nt.push_back(tunTo[i + 1]); ns.push_back(skipTo[i + 1]); nc.push_back(0);
        }
        Log("infrastructure: %s as biarcs, %d of %zu pieces split, %zu points", railNet ? "rail" : "road", split, n - 1, np.size());
        pts.swap(np); tunTo.swap(nt); skipTo.swap(ns); curveTo.swap(nc); tanAt.swap(nTan);
        if (smoothRoad) {
            // a road like the game's own tool draws it: every piece an arc continuing the piece before (curve), the
            // arcs in pieces of 60 m at most along their circle (an arc piece of 200 m was refused - interchanges,
            // 2026-11-30), a near-straight one in pieces of 150 m; the first piece and bridge / tunnel / station pieces
            // stay straight. Each point keeps its direction for the parallel line (concentric arcs).
            std::vector<V3> qp{ pts[0] }, qt{ tanAt[0] }; std::vector<char> qn{ tunTo[0] }, qs{ skipTo[0] }, qc{ 0 };
            float minRseen = 1e9f; int arcs = 0, tight = 0, biarcs = 0;
            // the smallest arc: 15 m, plus the parallel distance (the inner line's arc keeps 15 m) - an 11 m arc was
            // refused (replay of the user's route 2026-12-01); a tighter one becomes a straight and the arcs after it
            // continue the tangent the road really has there (the running tangent, not the planned one)
            const float minArcR = (railNet ? 20.0f : 15.0f) + (g_infParallel ? InfPD() : 0.0f);
            V3 run = tanAt[0];
            for (size_t i = 0; i + 1 < pts.size(); ++i) {
                if (i > 0 && pts[i].y >= kInfWater && pts[i - 1].y < kInfWater && !tunTo[i] && !skipTo[i]) {   // past a bridge: its own direction
                    size_t k = i - 1; while (k > 0 && pts[k].y < kInfWater) --k;
                    float bx = pts[i].x - pts[k].x, bz = pts[i].z - pts[k].z, bl = hypotf(bx, bz); if (bl > 1) run = { bx / bl, 0, bz / bl };
                }
                const V3 A = pts[i], B = pts[i + 1]; const V3 tA = run;
                const bool rigidB = tunTo[i + 1] || skipTo[i + 1] || A.y < kInfWater || B.y < kInfWater;
                float cx = B.x - A.x, cz = B.z - A.z, cl = hypotf(cx, cz);
                float cr = tA.x * cz - tA.z * cx;
                bool tooTight = false, flat = false;
                if (!(i == 0 || rigidB || cl < 1 || fabsf(cr) < 1e-3f * cl)) { float Rt = fabsf((cl * cl) / (2 * cr)); if (Rt < minArcR) { tooTight = true; ++tight; } if (Rt > 1500) flat = true; }
                // (an "arc" of over 1.5 km radius is a straight: the route's interchanges look for straight pieces)
                if (i == 0 || rigidB || cl < 1 || fabsf(cr) < 1e-3f * cl || tooTight || flat) {          // straight
                    int n = std::max(1, (int)ceilf(cl / 150));
                    for (int q = 1; q <= n; ++q) { V3 P = q == n ? B : V3{ A.x + cx * q / n, 0, A.z + cz * q / n }; if (q < n) P.y = eng::TerrainHeight(P.x, P.z);
                        qp.push_back(P); qt.push_back(V3{ cx / std::max(cl, 0.01f), 0, cz / std::max(cl, 0.01f) }); qn.push_back(q == n ? tunTo[i + 1] : 0); qs.push_back(q == n ? skipTo[i + 1] : 0); qc.push_back(i > 0 && !rigidB && !tooTight && !flat && cl >= 1 && fabsf(cr) >= 1e-3f * cl); }
                    if (cl >= 1) run = { cx / cl, 0, cz / cl };
                    continue;
                }
                // One arc from the running tangent to B ends with the tangent mirrored about the chord. On a nearly straight
                // line that error does not die out - each arc turns it the other way, and the road swings right, left, right
                // (user 2026-12-11, two screenshots: waves of ~130 m, 3-4 m high, on straights; 32 m pieces with +-6 deg to
                // their chords). So when the arc's end tangent is off the planned one by over 1.5 deg, the piece is two arcs
                // (a biarc) that end exactly on the planned tangent: the error is gone at every point.
                auto arcTo = [&](const V3& A1, const V3& tA1, const V3& B1, char tunB, char skipB) {
                    const float cx1 = B1.x - A1.x, cz1 = B1.z - A1.z, cl1 = hypotf(cx1, cz1), cr1 = tA1.x * cz1 - tA1.z * cx1;
                    // an arc whose chord lies more than 75 deg off the running tangent turns over 150 deg - a hook / loop (the ring
                    // at the end of the road, 2026-12-11): a straight piece instead
                    const bool hook = cl1 >= 1 && (tA1.x * cx1 + tA1.z * cz1) / cl1 < 0.26f;
                    if (cl1 < 1 || fabsf(cr1) < 1e-3f * cl1 || hook) { qp.push_back(B1); qt.push_back(V3{ cx1 / std::max(cl1, 0.01f), 0, cz1 / std::max(cl1, 0.01f) }); qn.push_back(tunB); qs.push_back(skipB); qc.push_back(0);
                        if (cl1 >= 1) run = { cx1 / cl1, 0, cz1 / cl1 }; return; }
                    float R1 = (cl1 * cl1) / (2 * cr1);                                      // signed: centre to the left of tA when > 0
                    V3 O1{ A1.x - tA1.z * R1, 0, A1.z + tA1.x * R1 };
                    float a0 = atan2f(A1.z - O1.z, A1.x - O1.x), a1 = atan2f(B1.z - O1.z, B1.x - O1.x), da = a1 - a0;
                    if (R1 > 0) { while (da <= 0) da += 2 * kPi; } else { while (da >= 0) da -= 2 * kPi; }
                    float arcLen = fabsf(da * R1); minRseen = std::min(minRseen, fabsf(R1)); ++arcs;
                    int n = std::max(1, (int)ceilf(arcLen / (fabsf(R1) > 2000 ? 150.0f : 60.0f)));
                    for (int q = 1; q <= n; ++q) {
                        float a = a0 + da * q / n; V3 P = q == n ? B1 : V3{ O1.x + cosf(a) * fabsf(R1), 0, O1.z + sinf(a) * fabsf(R1) };
                        if (q < n) P.y = eng::TerrainHeight(P.x, P.z);
                        V3 tg = R1 > 0 ? V3{ -sinf(a), 0, cosf(a) } : V3{ sinf(a), 0, -cosf(a) };
                        if (q == n) run = tg;
                        qp.push_back(P); qt.push_back(tg); qn.push_back(q == n ? tunB : 0); qs.push_back(q == n ? skipB : 0); qc.push_back(1);
                    }
                };
                bool twoArcs = false;
                if (i + 2 < pts.size() && !rigidB && i + 1 < tanAt.size() && cl > (railNet ? 14.0f : 24.0f)) {   // (rail: 20 m pieces of a curve lagged and then went straight - a 26 deg elbow)
                    const V3 c{ cx / cl, 0, cz / cl }; const float dd = tA.x * c.x + tA.z * c.z;
                    const V3 te{ 2 * dd * c.x - tA.x, 0, 2 * dd * c.z - tA.z }, tB = tanAt[i + 1];
                    if (acosf(std::clamp(te.x * tB.x + te.z * tB.z, -1.0f, 1.0f)) > 0.026f) {
                        const float vv = cx * cx + cz * cz, bb = cx * (tA.x + tB.x) + cz * (tA.z + tB.z), aa = 2 * (tA.x * tB.x + tA.z * tB.z) - 2;
                        const float d = fabsf(aa) < 1e-5f ? (bb > 1e-4f ? vv / (2 * bb) : -1) : (bb - sqrtf(std::max(0.0f, bb * bb - aa * vv))) / aa;
                        if (d > 0.5f && d < cl) {
                            const V3 Q0{ A.x + tA.x * d, 0, A.z + tA.z * d }, Q1{ B.x - tB.x * d, 0, B.z - tB.z * d };
                            V3 J{ (Q0.x + Q1.x) / 2, 0, (Q0.z + Q1.z) / 2 }; J.y = eng::TerrainHeight(J.x, J.z);
                            const float jl = hypotf(Q1.x - Q0.x, Q1.z - Q0.z);
                            const V3 tJ = jl > 0.01f ? V3{ (Q1.x - Q0.x) / jl, 0, (Q1.z - Q0.z) / jl } : tA;
                            const float l1 = hypotf(J.x - A.x, J.z - A.z), l2 = hypotf(B.x - J.x, B.z - J.z);
                            const float r1 = l1 > 1 ? l1 * l1 / (2 * std::max(1e-3f, fabsf(tA.x * (J.z - A.z) - tA.z * (J.x - A.x)))) : 1e9f;
                            const float r2 = l2 > 1 ? l2 * l2 / (2 * std::max(1e-3f, fabsf(tJ.x * (B.z - J.z) - tJ.z * (B.x - J.x)))) : 1e9f;
                            if (J.y >= kInfWater && eng::Occupied(J.x, J.z) != 1 && l1 > (railNet ? 5 : 8) && l2 > (railNet ? 5 : 8) && r1 >= minArcR && r2 >= minArcR) {
                                arcTo(A, tA, J, 0, 0); arcTo(J, run, B, tunTo[i + 1], skipTo[i + 1]); twoArcs = true; ++biarcs;
                            }
                        }
                    }
                }
                if (!twoArcs) arcTo(A, tA, B, tunTo[i + 1], skipTo[i + 1]);
            }
            Log("infrastructure: road as arcs continuing each other - %d arcs (%d pieces as two arcs to keep the planned tangent), smallest radius %.0f m (%d tighter than %.0f m made straight), %zu -> %zu points", arcs, biarcs, minRseen > 1e8f ? 0.0f : minRseen, tight, minArcR, pts.size(), qp.size());
            pts.swap(qp); tanAt.swap(qt); tunTo.swap(qn); skipTo.swap(qs); curveTo.swap(qc);
        }
    }
    // height profile: the road's own height at every point, steeper than the mode allows -> the low side is raised
    // (two passes, forward and back), at most 12 m over the ground; ha = height over the ground
    // over water: the points in the water are dropped, the two dry points round them become one bridge piece (the
    // game builds the bridge from bank to bank and sets its height itself)
    std::vector<char> bridgeTo;                              // bridgeTo[i]: the piece ending at point i is a bridge
    {   std::vector<V3> keep, ta; std::vector<char> bt, tt, kt, ct;
        for (size_t i = 0; i < pts.size(); ++i) {
            if (pts[i].y < kInfWater && i > 0 && i + 1 < pts.size() && !skipTo[i] && !(i + 1 < pts.size() && skipTo[i + 1])) continue;
            bool overWater = !keep.empty() && pts[i - 1].y < kInfWater;
            keep.push_back(pts[i]); bt.push_back(overWater); tt.push_back(tunTo[i]); kt.push_back(skipTo[i]); ct.push_back(curveTo[i] && !overWater);
            if (!tanAt.empty()) ta.push_back(tanAt[i]);
        }
        pts.swap(keep); bridgeTo.swap(bt); tunTo.swap(tt); skipTo.swap(kt); curveTo.swap(ct); if (!tanAt.empty()) tanAt.swap(ta);
    }
    std::vector<float> h(pts.size()), L(pts.size(), 0), cap(pts.size());
    for (size_t i = 0; i < pts.size(); ++i) {
        h[i] = pts[i].y; cap[i] = pts[i].y + 12;
        if (bridgeTo[i] || (i + 1 < pts.size() && bridgeTo[i + 1])) cap[i] = pts[i].y;   // bridge ends stay on the bank
        if (tunTo[i] || (i + 1 < pts.size() && tunTo[i + 1])) h[i] = cap[i] = pts[i].y + kInfPortal;   // tunnel portals under the ground
        if (skipTo[i] || (i + 1 < pts.size() && skipTo[i + 1])) { h[i] = cap[i] = pts[i].y; bridgeTo[i] = bridgeTo[i] || skipTo[i]; }   // station ends on the ground
        if (i) L[i] = hypotf(pts[i].x - pts[i - 1].x, pts[i].z - pts[i - 1].z);
    }
    // cuttings first (user: "levelling"): where the way climbs steeper than the mode allows - and down to a tunnel
    // portal - the high side is lowered, at most 6 m into the ground (the game digs the cutting: a 100 m piece from the
    // ground to 6 m under it was taken); then the low side is raised (embankment, at most 12 m)
    const float maxG = g_infNet == 1 ? std::min(M.maxGrade * 0.35f, 0.035f) : M.maxGrade;
    std::vector<float> floorH(pts.size());
    for (size_t i = 0; i < pts.size(); ++i) floorH[i] = (tunTo[i] || (i + 1 < pts.size() && tunTo[i + 1]) || skipTo[i] || (i + 1 < pts.size() && skipTo[i + 1])) ? h[i] : pts[i].y - 6;
    for (int it = 0; it < 4; ++it) {
        for (size_t i = 1; i < pts.size(); ++i) if (!bridgeTo[i] && !tunTo[i]) h[i] = std::max(floorH[i], std::min(h[i], h[i - 1] + maxG * L[i]));
        for (size_t i = pts.size() - 1; i-- > 0;) if (!bridgeTo[i + 1] && !tunTo[i + 1]) h[i] = std::max(floorH[i], std::min(h[i], h[i + 1] + maxG * L[i + 1]));
    }
    h.front() = pts.front().y; h.back() = pts.back().y;
    for (int it = 0; it < 4; ++it) {
        for (size_t i = 1; i < pts.size(); ++i) if (!bridgeTo[i] && !tunTo[i]) h[i] = std::max(h[i], std::min(cap[i], h[i - 1] - maxG * L[i]));
        for (size_t i = pts.size() - 1; i-- > 0;) if (!bridgeTo[i + 1] && !tunTo[i + 1]) h[i] = std::max(h[i], std::min(cap[i], h[i + 1] - maxG * L[i + 1]));
    }
    h.front() = pts.front().y; h.back() = pts.back().y;      // the ends sit on the ground (they join other roads)
    for (size_t i = 1; i < pts.size(); ++i) {
        if (skipTo[i]) { g_infLen += L[i]; continue; }       // through a station: its own track
        if (L[i] < 0.5f) continue;                           // a point twice: no piece of no length (it was refused as a stub)
        InfPiece pc{ pts[i - 1], pts[i], h[i - 1] - pts[i - 1].y, h[i] - pts[i].y, bridgeTo[i] != 0, tunTo[i] != 0 };
        pc.curve = curveTo[i] != 0;
        if (pc.bridge) { pc.ha = pc.hb = 0; ++g_infBridges; }
        if (pc.tunnel) { pc.ha = pc.hb = kInfPortal; ++g_infTunnels; }
        if (joinStart && i == 1) pc.join = 1;
        if (joinEnd && i + 1 == pts.size()) pc.join = 2;
        g_infRoute.push_back(pc);
        g_infLen += L[i];
        if (!pc.bridge && !pc.tunnel) g_infMaxGrade = std::max(g_infMaxGrade, fabsf(h[i] - h[i - 1]) / std::max(1.0f, L[i]));
        if (!pc.bridge && !pc.tunnel && (pc.ha > 1 || pc.hb > 1)) ++g_infRaised;
        if (!pc.bridge && !pc.tunnel && (pc.ha < -1 || pc.hb < -1)) ++g_infCuts;
    }
    // parallel route (user, 2026-11-29): the same way shifted sideways by InfPD() (axis to axis), the shift
    // taken along the corner bisector so both lines keep the distance; the same heights (deck / cutting levels) and
    // the same bridge / tunnel pieces. Ends are not joined to anything; past a station it runs beside the building.
    g_infRoute2.clear();
    if (g_infParallel && pts.size() >= 2) {
        std::vector<V3> op(pts.size());
        // A station without a second track: the parallel line must not run through its building. At 5 m between the tracks it
        // did (the pieces over the platform were refused - 6 of 250 at the stations, 2026-12-11); the line swings out to the
        // distance the platform needs (16 m: 18 m beside it was always taken) along the station and 60 m before and after it.
        std::vector<float> offD(pts.size(), InfPD());
        if (g_infNet == 1) for (auto& st : g_infStationList) {
            size_t ie1 = SIZE_MAX, ie2 = SIZE_MAX;
            for (size_t i = 0; i < pts.size(); ++i) { if (hypotf(pts[i].x - st.e1.x, pts[i].z - st.e1.z) < 4) ie1 = i; if (hypotf(pts[i].x - st.e2.x, pts[i].z - st.e2.z) < 4) ie2 = i; }
            if (ie1 == SIZE_MAX || ie2 == SIZE_MAX || ie2 < ie1) continue;
            float ux = st.e2.x - st.e1.x, uz = st.e2.z - st.e1.z; const float ul = std::max(1.0f, hypotf(ux, uz)); ux /= ul; uz /= ul;
            const float Dst = st.two ? fabsf((st.f1.x - st.e1.x) * -uz + (st.f1.z - st.e1.z) * ux) : std::max(InfPD(), 16.0f);   // the station's second track / room beside a single one
            std::vector<float> sarc(pts.size(), 0); for (size_t i = 1; i < pts.size(); ++i) sarc[i] = sarc[i - 1] + hypotf(pts[i].x - pts[i - 1].x, pts[i].z - pts[i - 1].z);
            for (size_t i = 0; i < pts.size(); ++i) {
                const float d = sarc[i] < sarc[ie1] ? sarc[ie1] - sarc[i] : sarc[i] > sarc[ie2] ? sarc[i] - sarc[ie2] : 0.0f;
                if (d >= 60) continue;
                float w = 1 - d / 60; w = w * w * (3 - 2 * w);
                offD[i] = InfPD() + (Dst - InfPD()) * w;
            }
        }
        for (size_t i = 0; i < pts.size(); ++i) {
            float nx = 0, nz = 0;
            auto addN = [&](const V3& a, const V3& b) { float l = hypotf(b.x - a.x, b.z - a.z); if (l > 0.01f) { nx += -(b.z - a.z) / l; nz += (b.x - a.x) / l; } };
            // next to an arc the line's direction is that of the straight on the other side (the arc is tangent to it):
            // the shifted arc then stays concentric
            bool arcIn = curveTo[i] != 0, arcOut = i + 1 < pts.size() && curveTo[i + 1];
            if (i < tanAt.size()) {   // rail / smooth road: the point's own direction; at a kink (an arc into a straight) the mitre
                // of the two directions, longer by 1/cos of half the kink (the inner line crossed the route there - refused)
                nx = -tanAt[i].z; nz = tanAt[i].x; arcIn = arcOut = true;
                if (i + 1 < pts.size() && !curveTo[i + 1] && !isLead(pts[i])) {   // (a lead point has no kink: square across)
                    float ox = pts[i + 1].x - pts[i].x, oz = pts[i + 1].z - pts[i].z, ol = hypotf(ox, oz);
                    if (ol > 0.5f) { ox /= ol; oz /= ol; float bx = tanAt[i].x + ox, bz = tanAt[i].z + oz, bl = hypotf(bx, bz);
                        if (bl > 0.2f) { bx /= bl; bz /= bl; float c = std::max(0.5f, bx * ox + bz * oz); nx = -bz / c; nz = bx / c; } }
                }
            }
            else if (arcIn && i + 1 < pts.size() && !arcOut) addN(pts[i], pts[i + 1]);
            else if (arcOut && i > 0 && !arcIn) addN(pts[i - 1], pts[i]);
            else {
                if (i > 0) addN(pts[i - 1], pts[i]);
                if (i + 1 < pts.size()) addN(pts[i], pts[i + 1]);
            }
            float nl = hypotf(nx, nz); if (nl < 0.01f) { nx = 0; nz = 1; nl = 1; }
            if (i >= tanAt.size()) { nx /= nl; nz /= nl; }                  // (a mitre keeps its length)
            float sc = 1.0f;                                    // bisector: longer shift at a corner, capped at 2x
            if (i > 0 && i + 1 < pts.size() && !arcIn && !arcOut) { float l = hypotf(pts[i + 1].x - pts[i].x, pts[i + 1].z - pts[i].z); if (l > 0.01f) sc = std::min(2.0f, 1.0f / std::max(0.5f, fabsf(-(pts[i + 1].z - pts[i].z) / l * nx + (pts[i + 1].x - pts[i].x) / l * nz))); }
            op[i] = { pts[i].x + nx * offD[i] * sc, 0, pts[i].z + nz * offD[i] * sc };
            op[i].y = eng::TerrainHeight(op[i].x, op[i].z);
        }
        // on the inner side of an arc the shifted pieces get short (the game refuses road pieces under ~9 m): points
        // closer than 11 m to the last kept one are dropped (never next to a bridge / tunnel / station piece)
        // A station with a second track: the parallel line's points at the station's ends sit on that track's ends (smoothing
        // moved the approach points of 2 stations of 3, so the track was not found and its own piece was built over it and
        // refused: 5 pieces of 249, 2026-12-11)
        if (g_infNet == 1) for (auto& st : g_infStationList) if (st.two) for (size_t i = 0; i < pts.size(); ++i) {
            if (hypotf(pts[i].x - st.e1.x, pts[i].z - st.e1.z) < 1.0f) op[i] = st.f1;
            else if (hypotf(pts[i].x - st.e2.x, pts[i].z - st.e2.z) < 1.0f) op[i] = st.f2;
        }
        std::vector<size_t> keep{ 0 };
        for (size_t i = 1; i < pts.size(); ++i) {
            bool plain = tanAt.empty() && !bridgeTo[i] && !tunTo[i] && !skipTo[i] && !curveTo[i] && (i + 1 == pts.size() || (!bridgeTo[i + 1] && !tunTo[i + 1] && !skipTo[i + 1] && !curveTo[i + 1]));
            if (plain && i + 1 < pts.size() && hypotf(op[i].x - op[keep.back()].x, op[i].z - op[keep.back()].z) < 11) continue;
            // inside a sharp corner the shifted line runs backwards (crossed loop at the route start, in-game 2026-11-29)
            size_t lk = keep.back();
            if (plain && i + 1 < pts.size() && (op[i].x - op[lk].x) * (pts[i].x - pts[lk].x) + (op[i].z - op[lk].z) * (pts[i].z - pts[lk].z) <= 0) continue;
            keep.push_back(i);
        }
        if (g_infMidRail && g_infNet == 0) for (size_t kk = 1; kk < keep.size(); ++kk) {   // the track halfway between
            const size_t i = keep[kk], i0 = keep[kk - 1];
            if (bridgeTo[i] || tunTo[i]) continue;
            V3 a{ (pts[i0].x + op[i0].x) / 2, 0, (pts[i0].z + op[i0].z) / 2 }, b{ (pts[i].x + op[i].x) / 2, 0, (pts[i].z + op[i].z) / 2 };
            a.y = eng::TerrainHeight(a.x, a.z); b.y = eng::TerrainHeight(b.x, b.z);
            g_infMid.push_back({ a, b, 0, 0 });
        }
        // (2026-12-11: arcs concentric with the main line + joining short pieces were tried for the track between the roads:
        // 17 of 72 rail pieces refused against 6 of 116 for every piece an arc from the running tangent - the old way stays)
        int blocked = 0;
        auto at = [](const V3& p, const V3& q) { return hypotf(p.x - q.x, p.z - q.z) < 0.5f; };
        for (size_t kk = 1; kk < keep.size(); ++kk) {
            size_t i = keep[kk], i0 = keep[kk - 1];
            // A station's own track is not built (its pieces were refused over it); the line comes to its ends by the
            // offset swinging to the track's distance, and runs on from the other end
            if (skipTo[i]) { bool own = false; for (auto& st : g_infStationList) if (st.two && at(op[i], st.f2)) own = true; if (own) continue; }
            // (past a station the second track runs on: only the main line goes through the building)
            if (hypotf(op[i].x - op[i0].x, op[i].z - op[i0].z) < 3.0f) continue;   // (inside a hairpin the shifted line folds up)
            InfPiece pc{ op[i0], op[i], h[i0] - pts[i0].y, h[i] - pts[i].y, bridgeTo[i] != 0 && !skipTo[i], tunTo[i] != 0 };
            pc.curve = curveTo[i] && i0 + 1 == i;
            if (pc.bridge) pc.ha = pc.hb = 0;
            if (pc.tunnel) pc.ha = pc.hb = kInfPortal;
            if (!pc.bridge && !pc.tunnel) {
                // the parallel line keeps the main line's height over ITS ground (main absolute height minus the parallel
                // line's ground gave a 3-5 m embankment on a river bank where the ground falls - refused, replay 2026-12-01).
                // The parallel line lies on its own ground: small cuts / fills copied from the main line's profile made
                // its arc pieces refused (in-game 2026-11-29: 4 of 4 arcs with -0.6..-1.4 m); only real embankments
                // and cuttings (over 2 m) are kept
                pc.ha = fabsf(pc.ha) < 2 ? 0.0f : std::clamp(pc.ha, -6.0f, 12.0f); pc.hb = fabsf(pc.hb) < 2 ? 0.0f : std::clamp(pc.hb, -6.0f, 12.0f);
            }
            for (int s = 1; s < 8; ++s) if (eng::Occupied(pc.a.x + (pc.b.x - pc.a.x) * s / 8, pc.a.z + (pc.b.z - pc.a.z) * s / 8) == 1) { ++blocked; break; }
            g_infRoute2.push_back(pc);
        }
        {   // its own bridges (user's route 2026-12-01): 22 m aside the line meets the water elsewhere than the main line
            // - copied bridge flags left bridges ending in the river and road pieces in it (refused). Every wet stretch
            // (ground under the water level anywhere along it) becomes one bridge from the last dry point before it to
            // the first dry point after it, as the main line does; tunnels stay as they are.
            auto wet = [&](const V3& a, const V3& b) { float L = hypotf(b.x - a.x, b.z - a.z); int n = std::max(2, (int)(L / 5));
                for (int k = 0; k <= n; ++k) if (eng::TerrainHeight(a.x + (b.x - a.x) * k / n, a.z + (b.z - a.z) * k / n) < kInfWater) return true; return false; };
            std::vector<InfPiece> nr; int bridges2 = 0;
            // rail tracks a few metres apart cross where the main one does: its bridges are kept (measured again, the parallel
            // bridge took another bank - 30 m off and 75 deg aside, 2026-12-12) unless an ordinary piece really stands in water
            bool own = g_infNet != 1 || InfPD() >= 10;
            for (auto& q : g_infRoute2) if (!own && !q.bridge && !q.tunnel && (eng::TerrainHeight((q.a.x + q.b.x) / 2, (q.a.z + q.b.z) / 2) < 0.2f || eng::TerrainHeight(q.b.x, q.b.z) < 0.2f)) own = true;
            if (!own) nr = g_infRoute2;
            for (size_t k = 0; own && k < g_infRoute2.size();) {
                InfPiece p = g_infRoute2[k];
                if (p.tunnel || !wet(p.a, p.b)) { if (p.bridge) { p.bridge = false; } nr.push_back(p); ++k; continue; }
                // from p.a (dry: the end of the last dry piece, or the line's start) on to the first piece ending dry
                // and contiguous with the one before
                size_t e = k; while (e + 1 < g_infRoute2.size() && hypotf(g_infRoute2[e + 1].a.x - g_infRoute2[e].b.x, g_infRoute2[e + 1].a.z - g_infRoute2[e].b.z) < 0.5f
                                     && (eng::TerrainHeight(g_infRoute2[e].b.x, g_infRoute2[e].b.z) < kInfWater || wet(g_infRoute2[e + 1].a, g_infRoute2[e + 1].b))) ++e;
                InfPiece br = p; br.b = g_infRoute2[e].b; br.bridge = true; br.curve = false; br.ha = br.hb = 0;
                // its ends 4 m from the water (the line's last dry point lay 30 m inland after a corner arc: the 162 m
                // wooden bridge was refused, the same one 6 m shorter at each end built - 2026-12-05); the land
                // between goes as straight road on the bridge's line
                {   const float L = hypotf(br.b.x - br.a.x, br.b.z - br.a.z); float tw0 = -1, tw1 = -1;
                    const int n = std::max(2, (int)(L / 2));
                    for (int q = 0; q <= n; ++q) { const float t = L * q / n; if (eng::TerrainHeight(br.a.x + (br.b.x - br.a.x) * t / L, br.a.z + (br.b.z - br.a.z) * t / L) < kInfWater) { if (tw0 < 0) tw0 = t; tw1 = t; } }
                    if (tw0 >= 0 && L > 1) {
                        const float s0 = std::max(0.0f, tw0 - 4), s1 = std::min(L, tw1 + 4);
                        auto at = [&](float t) { V3 q{ br.a.x + (br.b.x - br.a.x) * t / L, 0, br.a.z + (br.b.z - br.a.z) * t / L }; q.y = eng::TerrainHeight(q.x, q.z); return q; };
                        const V3 A0 = br.a, B0 = br.b, A1 = at(s0), B1 = at(s1);
                        if (s0 > 8) { InfPiece rd = p; rd.a = A0; rd.b = A1; rd.bridge = false; rd.curve = false; rd.ha = rd.hb = 0; nr.push_back(rd); br.a = A1; }
                        if (L - s1 > 8) br.b = B1;
                        nr.push_back(br);
                        if (L - s1 > 8) { InfPiece rd = p; rd.a = B1; rd.b = B0; rd.bridge = false; rd.curve = false; rd.ha = rd.hb = 0; nr.push_back(rd); }
                        Log("infrastructure: parallel line's bridge %.0f %.0f -> %.0f %.0f trimmed to the water: %.0f m (was %.0f)", A0.x, A0.z, B0.x, B0.z, hypotf(br.b.x - br.a.x, br.b.z - br.a.z), L);
                    } else nr.push_back(br);
                }
                ++bridges2; k = e + 1;
            }
            // the piece after a bridge starts on it: it may not continue an arc it does not have
            for (size_t k = 1; k < nr.size(); ++k) if (nr[k - 1].bridge) nr[k].curve = false;
            if (bridges2) Log("infrastructure: parallel line - %d bridges of its own over the water", bridges2);
            g_infRoute2.swap(nr);
        }
        {   // The two bridges of a crossing side by side, of one length and parallel (user 2026-12-04: "make the bridges
            // the same length and parallel to each other" - each line found its own banks: 117 and 163 m, at 8 deg):
            // both span the union of the two wet stretches measured along the main bridge, the parallel one on the main
            // one's line moved sideways; the pieces next to them are moved onto the new ends.
            int aligned = 0;
            for (size_t mi = 0; mi < g_infRoute.size(); ++mi) {
                InfPiece& M = g_infRoute[mi]; if (!M.bridge) continue;
                const float Lm = hypotf(M.b.x - M.a.x, M.b.z - M.a.z); if (Lm < 5) continue;
                const float dx = (M.b.x - M.a.x) / Lm, dz = (M.b.z - M.a.z) / Lm, nx = -dz, nz = dx;
                const float mx = (M.a.x + M.b.x) / 2, mz = (M.a.z + M.b.z) / 2;
                size_t pi = SIZE_MAX; float bd = InfPD() * 2 + 30;
                for (size_t k = 0; k < g_infRoute2.size(); ++k) if (g_infRoute2[k].bridge) {
                    const InfPiece& P = g_infRoute2[k]; float d = hypotf((P.a.x + P.b.x) / 2 - mx, (P.a.z + P.b.z) / 2 - mz); if (d < bd) { bd = d; pi = k; } }
                if (pi == SIZE_MAX) continue;
                {   bool tight = false; for (auto& tb : g_infTightBanks) if (hypotf(tb.x - M.a.x, tb.z - M.a.z) < 3 || hypotf(tb.x - M.b.x, tb.z - M.b.z) < 3) tight = true;
                    if (tight) { Log("infrastructure: bridges at %.0f %.0f left as they are - a tight turn right at the bank", mx, mz); continue; } }
                InfPiece& P = g_infRoute2[pi];
                const float off = ((P.a.x + P.b.x) / 2 - mx) * nx + ((P.a.z + P.b.z) / 2 - mz) * nz;
                if (fabsf(off) < InfPD() * 0.5f) continue;
                auto par = [&](const V3& q) { return (q.x - M.a.x) * dx + (q.z - M.a.z) * dz; };
                const float pa = par(P.a), pb = par(P.b), u0 = std::min(0.0f, std::min(pa, pb)), u1 = std::max(Lm, std::max(pa, pb));
                auto at = [&](float t, float o) { V3 q{ M.a.x + dx * t + nx * o, 0, M.a.z + dz * t + nz * o }; q.y = eng::TerrainHeight(q.x, q.z); return q; };
                // the span: the main bridge's own if the moved copy has dry ends, else the union of both, widened by up to
                // 20 m a side until all four ends are dry
                const bool pRev = pb < pa;
                float t0 = 0, t1 = 0; V3 M0{}, M1{}, PA{}, PB{}; bool okSpan = false; const char* why = "an end in the water";
                const float cand[][2] = { { 0, Lm }, { u0, u1 }, { u0 - 10, u1 + 10 }, { u0 - 20, u1 + 20 } };
                for (auto& c : cand) {
                    t0 = c[0]; t1 = c[1];
                    M0 = at(t0, 0); M1 = at(t1, 0); const V3 P0 = at(t0, off), P1 = at(t1, off);
                    if (M0.y < kInfWater || M1.y < kInfWater || P0.y < kInfWater || P1.y < kInfWater) continue;
                    // (the copy must still cross all the parallel line's water)
                    if (std::min(t0, t1) > std::min(pa, pb) + 1 || std::max(t0, t1) < std::max(pa, pb) - 1) { why = "the copy misses water of the parallel line"; continue; }
                    PA = pRev ? P1 : P0; PB = pRev ? P0 : P1; okSpan = true; break;
                }
                if (!okSpan) { Log("infrastructure: bridges at %.0f %.0f left as they are - %s", mx, mz, why); continue; }
                // a straight piece on the bridge's line left under 15 m beside it is taken into the bridge (its far end
                // becomes the bridge's end - the 45 m lead is in two pieces, the wider span left 0..5 m of the first)
                for (int side = 0; side < 2; ++side) for (int it = 0; it < 3; ++it) {
                    for (auto* L : { &g_infRoute, &g_infRoute2 }) {
                        const bool isM = L == &g_infRoute; const InfPiece& B = isM ? M : P; const float o = isM ? 0.0f : off;
                        const bool startSide = (side == 0) != (!isM && pRev);   // the end at t0 is B.a unless the parallel runs reversed
                        const V3 endOld = startSide ? B.a : B.b;
                        for (size_t q = 0; q < L->size(); ++q) {
                            InfPiece& Q = (*L)[q]; if (Q.bridge) continue;
                            const bool before = hypotf(Q.b.x - endOld.x, Q.b.z - endOld.z) < 0.5f, after = hypotf(Q.a.x - endOld.x, Q.a.z - endOld.z) < 0.5f;
                            if (!(startSide ? before : after)) continue;
                            const V3 farE = startSide ? Q.a : Q.b;
                            const float tf = par(farE), lat = (farE.x - M.a.x) * nx + (farE.z - M.a.z) * nz - o;
                            const float tEnd = side == 0 ? t0 : t1, rest = side == 0 ? tEnd - tf : tf - tEnd;
                            if (rest >= 15 || fabsf(lat) > 2) continue;
                            if (side == 0) t0 = std::min(t0, tf); else t1 = std::max(t1, tf);
                        }
                    }
                }
                M0 = at(t0, 0); M1 = at(t1, 0); { const V3 P0 = at(t0, off), P1 = at(t1, off); PA = pRev ? P1 : P0; PB = pRev ? P0 : P1; }
                // pieces now lying wholly inside the span go (their ends between the old and the new bridge end)
                auto inside = [&](const InfPiece& Q, float o) { if (Q.bridge) return false; const float ta = par(Q.a), tb = par(Q.b);
                    const float la = (Q.a.x - M.a.x) * nx + (Q.a.z - M.a.z) * nz - o, lb = (Q.b.x - M.a.x) * nx + (Q.b.z - M.a.z) * nz - o;
                    return fabsf(la) < 2 && fabsf(lb) < 2 && std::min(ta, tb) >= t0 - 0.5f && std::max(ta, tb) <= t1 + 0.5f; };
                {   // the span may not run over a road piece it does not take in (a corner arc ending 10 m before the bank:
                    // the longer bridge lay over it - refused, 2026-12-05): any end of a piece not taken in, other than the
                    // old bridge ends, lying inside the new span near its line
                    bool over = false;
                    for (auto* L : { &g_infRoute, &g_infRoute2 }) { const float o = L == &g_infRoute ? 0.0f : off;
                        const V3 &e0 = L == &g_infRoute ? M.a : P.a, &e1 = L == &g_infRoute ? M.b : P.b;
                        for (auto& Q : *L) { if (Q.bridge || inside(Q, o)) continue;
                            for (const V3* w : { &Q.a, &Q.b }) {
                                if (hypotf(w->x - e0.x, w->z - e0.z) < 0.5f || hypotf(w->x - e1.x, w->z - e1.z) < 0.5f) continue;
                                const float tw = par(*w), lw = (w->x - M.a.x) * nx + (w->z - M.a.z) * nz - o;
                                if (tw > t0 + 0.5f && tw < t1 - 0.5f && fabsf(lw) < 8) over = true; } } }
                    if (over) { Log("infrastructure: bridges at %.0f %.0f left as they are - the wider span would run over a road piece", mx, mz); continue; } }
                // the neighbours must keep 15 m at least
                auto nb = [&](std::vector<InfPiece>& L, const V3& oldA, const V3& oldB, const V3& newA, const V3& newB, bool apply) {
                    for (auto& q : L) {
                        if (q.bridge || inside(q, &L == &g_infRoute ? 0.0f : off)) continue;   // (taken into the bridge)
                        const bool mA = hypotf(newA.x - oldA.x, newA.z - oldA.z) > 0.5f, mB = hypotf(newB.x - oldB.x, newB.z - oldB.z) > 0.5f;   // (an end left in place: nothing to check)
                        if (mA && hypotf(q.b.x - oldA.x, q.b.z - oldA.z) < 0.5f) { if (hypotf(newA.x - q.a.x, newA.z - q.a.z) < 15) return false; if (apply) { q.b = newA; q.curve = false; } }
                        if (mB && hypotf(q.a.x - oldB.x, q.a.z - oldB.z) < 0.5f) { if (hypotf(q.b.x - newB.x, q.b.z - newB.z) < 15) return false; if (apply) { q.a = newB; q.curve = false; } }
                    }
                    return true; };
                {   const bool okM = nb(g_infRoute, M.a, M.b, M0, M1, false), okP = nb(g_infRoute2, P.a, P.b, PA, PB, false);
                    if (!okM || !okP) { Log("infrastructure: bridges at %.0f %.0f left as they are - a piece next to the %s bridge would be under 15 m (span %.0f..%.0f)", mx, mz, okM ? "parallel" : "main", t0, t1); continue; } }
                const V3 oMa = M.a, oMb = M.b, oPa = P.a, oPb = P.b;
                // the absorbed pieces out first; the old bridge ends then lie on the next pieces' ends - those move
                std::vector<std::pair<V3, V3>> gone;   // removed piece ends: whoever met them now meets the new bridge end
                for (auto* L : { &g_infRoute, &g_infRoute2 }) { const float o = L == &g_infRoute ? 0.0f : off;
                    for (size_t q = 0; q < L->size();) { if (inside((*L)[q], o)) { gone.push_back({ (*L)[q].a, (*L)[q].b }); L->erase(L->begin() + q); } else ++q; } }
                // (indices moved: find the two bridges again)
                InfPiece* Mp = nullptr; InfPiece* Pp = nullptr;
                for (auto& q : g_infRoute) if (q.bridge && hypotf(q.a.x - oMa.x, q.a.z - oMa.z) < 0.5f && hypotf(q.b.x - oMb.x, q.b.z - oMb.z) < 0.5f) Mp = &q;
                for (auto& q : g_infRoute2) if (q.bridge && hypotf(q.a.x - oPa.x, q.a.z - oPa.z) < 0.5f && hypotf(q.b.x - oPb.x, q.b.z - oPb.z) < 0.5f) Pp = &q;
                if (!Mp || !Pp) continue;
                // every free end that met a removed piece or an old bridge end: onto the new end on that side
                auto snapEnds = [&](std::vector<InfPiece>& L, const V3& nA, const V3& nB, const V3& oA, const V3& oB) {
                    for (auto& q : L) { if (q.bridge) continue;
                        for (V3* e : { &q.a, &q.b }) {
                            bool hitA = hypotf(e->x - oA.x, e->z - oA.z) < 0.5f, hitB = hypotf(e->x - oB.x, e->z - oB.z) < 0.5f;
                            for (auto& g : gone) for (const V3* ge : { &g.first, &g.second }) if (hypotf(e->x - ge->x, e->z - ge->z) < 0.5f) {
                                if (hypotf(ge->x - nA.x, ge->z - nA.z) < hypotf(ge->x - nB.x, ge->z - nB.z)) hitA = true; else hitB = true; }
                            if (hitA) { *e = nA; q.curve = false; } else if (hitB) { *e = nB; q.curve = false; }
                        } } };
                snapEnds(g_infRoute, M0, M1, oMa, oMb); snapEnds(g_infRoute2, PA, PB, oPa, oPb);
                Mp->a = M0; Mp->b = M1; Pp->a = PA; Pp->b = PB; ++aligned;
                Log("infrastructure: bridges side by side: %.0f m each, %.0f m apart (were %.0f and %.0f m)", t1 - t0, fabsf(off), Lm, hypotf(oPb.x - oPa.x, oPb.z - oPa.z));
            }
            (void)aligned;
        }
        int kinks2 = 0; float worst2 = 0;
        for (size_t k = 1; k < g_infRoute2.size(); ++k) {
            const InfPiece &p0 = g_infRoute2[k - 1], &p1 = g_infRoute2[k];
            if (p1.curve || p0.curve) continue;
            float a1 = atan2f(p0.b.z - p0.a.z, p0.b.x - p0.a.x), a2 = atan2f(p1.b.z - p1.a.z, p1.b.x - p1.a.x);
            float kk = fabsf(remainderf(a2 - a1, 6.2831853f)) * 57.29578f;
            if (kk > 1.0f) ++kinks2;
            worst2 = std::max(worst2, kk);
        }
        if (!railNet && (joinStart || joinEnd)) {
            std::vector<std::vector<V3>> NL2; eng::ListNetLines(0xf7a0, NL2);
            if (joinStart) InfJoinParallel(true, NL2);
            if (joinEnd) InfJoinParallel(false, NL2);
        }
        Log("infrastructure: parallel route %.0f m aside, %d pieces, %d cross a building; straight joints bent over 1 deg: %d, worst %.1f deg", InfPD(), (int)g_infRoute2.size(), blocked, kinks2, worst2);
    }
    char b[220]; snprintf(b, sizeof(b), T("Путь: %.0f м, %d кусков, наибольший уклон %.1f %%, насыпей %d, выемок %d, мостов %d, тоннелей %d, станций %d, примыканий %d"), g_infLen, (int)g_infRoute.size(), g_infMaxGrade * 100, g_infRaised, g_infCuts, g_infBridges, g_infTunnels, (int)g_infStationList.size(), g_infJoined);
    g_infNote = b;
    float lo = 1e9f, hi = -1e9f; V3 low{}; for (auto& q : pts) { if (q.y < lo) { lo = q.y; low = q; } hi = std::max(hi, q.y); }
    Log("infrastructure: lowest point %.0f %.0f", low.x, low.z);
    Log("infrastructure: route mode %d seed %u: %.0f m, %d pieces, max grade %.1f %%, raised %d, cuts %d, bridges %d, tunnels %d, stations %d, joins %d, net %d, ground %.0f..%.0f m", g_infMode, g_infSeed, g_infLen, (int)g_infRoute.size(), g_infMaxGrade * 100, g_infRaised, g_infCuts, g_infBridges, g_infTunnels, (int)g_infStationList.size(), g_infJoined, g_infNet, lo, hi);
}
static bool g_infAutoIc = false;     // interchanges at the crossings with built roads (interchange.inl)
// one-way roads (user 2026-12-02: "ask whether to build one-way roads where needed - a thin one-lane road, or the usual
// two-lane asphalt with arrows"): the route and its parallel line each one way (right-hand traffic), interchange ramps
// along the traffic; kind 0 one-lane road, 1 the road kind itself with the one-way flag (asphalt only: gravel shows no
// direction, in game 2026-12-02)
static bool g_infOneWay = false; static int g_infOneWayKind = 0;
static bool InfAsphalt(const InfKind& k) { return strstr(k.tool, "asphalt") != nullptr; }
static void OneWayUi(bool& on, int& kind, const InfKind& surface, const char* tip) {
    ImGui::Checkbox(T("односторонние дороги, где нужно"), &on);
    ImGui::SetItemTooltip("%s", T(tip));
    if (!on) return;
    ImGui::Indent();
    if (ImGui::RadioButton(T("однополосная дорога (узкая)"), kind == 0)) kind = 0;
    const bool asp = InfAsphalt(surface);
    ImGui::BeginDisabled(!asp);
    if (ImGui::RadioButton(T("двухполосная со стрелками"), kind == 1)) kind = 1;
    ImGui::EndDisabled();
    if (!asp) { if (kind == 1) kind = 0; ImGui::TextDisabled("%s", T("Двухполосная односторонняя — только асфальт: на гравии игра направление не показывает (проверено).")); }
    ImGui::Unindent();
}
// +1: the parallel line lies left of the route (right-hand traffic: the route runs forward, the parallel line back)
static float InfOwSign() {
    if (g_infRoute.empty() || g_infRoute2.empty()) return 1;
    const InfPiece& r0 = g_infRoute[g_infRoute.size() / 2]; float tx = r0.b.x - r0.a.x, tz = r0.b.z - r0.a.z, bd = 1e9f, sg = 1;
    for (auto& q : g_infRoute2) { float d = hypotf(q.a.x - r0.a.x, q.a.z - r0.a.z); if (d < bd) { bd = d; sg = (-(q.a.x - r0.a.x) * tz + (q.a.z - r0.a.z) * tx) >= 0 ? 1.0f : -1.0f; } }
    return sg;
}
static void InfOneWayJob(eng::InstantJob& j, const InfPiece& p, float sg) {
    if (!g_infOneWay || !g_infParallel || g_infNet != 0 || p.tunnel) return;
    if (!p.bridge && g_infOneWayKind == 0) { const InfKind& k = kInfRoads[7]; j.type = k.tool; j.lineType = k.type; j.sub = k.sub; }
    else if (!p.bridge && !InfAsphalt(kInfRoads[g_infKind])) return;
    const float fx = (p.b.x - p.a.x) * sg, fz = (p.b.z - p.a.z) * sg;
    j.oneWay = (j.b.x - j.a.x) * fx + (j.b.z - j.a.z) * fz > 0 ? 1 : 2;
}
static void IcAutoForRoute(std::vector<InfPiece>& route, std::vector<InfPiece>* route2, std::vector<eng::InstantJob>& extra);
static void IcAutoSelf(std::vector<InfPiece>& route, std::vector<InfPiece>* route2, std::vector<eng::InstantJob>& extra);
// Crossings (user, 2026-12-01: "in places no road at all"): a piece crossing another road in its middle is refused by
// the game - the route crossing itself, the parallel line crossing the route, the route crossing a road of the game
// lost all those pieces. Every crossing becomes a junction: both pieces are cut at the crossing point. A piece is a
// straight, or an arc continuing the tangent of the piece before it (curve) - its shape is rebuilt the same way.
static std::vector<V3> InfShape(const InfPiece& p, V3 t0) {
    std::vector<V3> s{ p.a };
    float cx = p.b.x - p.a.x, cz = p.b.z - p.a.z, cl = hypotf(cx, cz), cr = t0.x * cz - t0.z * cx;
    if (!p.curve || cl < 1 || fabsf(cr) < 1e-3f * cl) { int n = std::max(1, (int)(cl / 5)); for (int k = 1; k <= n; ++k) s.push_back({ p.a.x + cx * k / n, 0, p.a.z + cz * k / n }); return s; }
    float R = cl * cl / (2 * cr); V3 O{ p.a.x - t0.z * R, 0, p.a.z + t0.x * R };
    float a0 = atan2f(p.a.z - O.z, p.a.x - O.x), a1 = atan2f(p.b.z - O.z, p.b.x - O.x), da = a1 - a0;
    if (R > 0) { while (da <= 0) da += 2 * kPi; } else { while (da >= 0) da -= 2 * kPi; }
    int n = std::max(2, (int)(fabsf(da * R) / 5));
    for (int k = 1; k <= n; ++k) { float a = a0 + da * k / n; s.push_back(k == n ? p.b : V3{ O.x + cosf(a) * fabsf(R), 0, O.z + sinf(a) * fabsf(R) }); }
    return s;
}
static bool SegCross(const V3& a, const V3& b, const V3& c, const V3& d, float& t, float& u) {
    float rx = b.x - a.x, rz = b.z - a.z, sx = d.x - c.x, sz = d.z - c.z, den = rx * sz - rz * sx;
    if (fabsf(den) < 1e-6f) return false;
    t = ((c.x - a.x) * sz - (c.z - a.z) * sx) / den; u = ((c.x - a.x) * rz - (c.z - a.z) * rx) / den;
    return t > 0 && t < 1 && u > 0 && u < 1;
}
static std::vector<std::vector<V3>> InfShapes(const std::vector<InfPiece>& L) {   // every piece's shape, tangents carried along
    std::vector<std::vector<V3>> S; V3 t{ 1, 0, 0 };
    for (size_t k = 0; k < L.size(); ++k) {
        const InfPiece& p = L[k]; float cx = p.b.x - p.a.x, cz = p.b.z - p.a.z, cl = std::max(0.01f, hypotf(cx, cz)); V3 ch{ cx / cl, 0, cz / cl };
        if (!p.curve || k == 0) t = ch;
        S.push_back(InfShape(p, t));
        if (p.curve && k > 0) { float d = t.x * ch.x + t.z * ch.z; t = { 2 * d * ch.x - t.x, 0, 2 * d * ch.z - t.z }; } else t = ch;   // end tangent
    }
    return S;
}
static void InfCutAt(std::vector<InfPiece>& L, size_t k, const V3& X, bool firstRev, bool secondStraight) {
    InfPiece p = L[k], q = L[k];
    float la = hypotf(X.x - p.a.x, X.z - p.a.z), lb = hypotf(p.b.x - X.x, p.b.z - X.z), f = la / std::max(0.01f, la + lb);
    float hx = p.ha + (p.hb - p.ha) * f;
    p.b = X; p.hb = hx; q.a = X; q.ha = hx;
    if (firstRev) { p.rev = true; p.curve = false; }
    if (secondStraight) q.curve = false;
    L[k] = p; L.insert(L.begin() + k + 1, q);
}
// the end e (0 a, 1 b) of piece k moved to X, with the neighbouring piece sharing that joint
static void InfMoveJoint(std::vector<InfPiece>& L, size_t k, int e, const V3& X) {
    V3 old = e ? L[k].b : L[k].a;
    (e ? L[k].b : L[k].a) = X;
    if (e && k + 1 < L.size() && hypotf(L[k + 1].a.x - old.x, L[k + 1].a.z - old.z) < 0.5f) L[k + 1].a = X;
    if (!e && k > 0 && hypotf(L[k - 1].b.x - old.x, L[k - 1].b.z - old.z) < 0.5f) L[k - 1].b = X;
}
static std::vector<V3> g_infJoints;      // crossings made junctions (their ends must snap onto the node there)
// which ends of a route piece are snapped: the start when it continues the piece before (or lies on a crossing), the end
// only on a crossing - a free end beside the other line was attached to it by the snap and refused
static int InfSnapMask(const V3& a, const V3& b, const V3& prevEnd, const std::vector<InfPiece>* line = nullptr) {
    auto onJoint = [&](const V3& p) { for (auto& q : g_infJoints) if (hypotf(q.x - p.x, q.z - p.z) < 1.0f) return true; return false; };
    // a start on the line's own node (the end of another of its pieces) is snapped too: the parallel line near a bridge
    // lead-in started unsnapped on its own node and every piece after it was refused (in game 2026-12-04)
    // and so is an end on the start of another of its pieces: a retried piece between two built ones, its end left
    // unsnapped on the next piece's node, was refused six rounds running
    auto ownNode = [&](const V3& p, bool atStart) { if (line) for (auto& q : *line) { const V3& e = atStart ? q.a : q.b; if (hypotf(e.x - p.x, e.z - p.z) < 0.5f) return true; } return false; };
    bool snapA = hypotf(prevEnd.x - a.x, prevEnd.z - a.z) < 0.5f || onJoint(a) || ownNode(a, false), snapB = onJoint(b) || ownNode(b, true);
    return (snapA ? 0 : 1) | (snapB ? 0 : 2);
}
static void InfSplitCrossings(std::vector<InfPiece>& r1, std::vector<InfPiece>& r2) {
    std::vector<std::vector<InfPiece>*> lists{ &r1, &r2 };
    int splits = 0, game = 0;
    std::vector<V3> done;                                  // crossings handled (a joint moved onto one met it again)
    // 1) the route's own crossings (itself, the parallel line, each other)
    for (int pass = 0; pass < 200; ++pass) {
        bool found = false;
        std::vector<std::vector<std::vector<V3>>> SS{ InfShapes(r1), InfShapes(r2) };
        for (int li = 0; li < 2 && !found; ++li) for (size_t k = 0; k < lists[li]->size() && !found; ++k) {
            const InfPiece P = (*lists[li])[k]; if (P.bridge || P.tunnel || P.join) continue;
            for (int lj = li; lj < 2 && !found; ++lj) for (size_t m = (lj == li ? k + 2 : 0); m < lists[lj]->size() && !found; ++m) {
                const InfPiece Q = (*lists[lj])[m]; if (Q.bridge || Q.tunnel || Q.join) continue;
                const auto& A = SS[li][k]; const auto& B = SS[lj][m];
                for (size_t i = 0; i + 1 < A.size() && !found; ++i) for (size_t j = 0; j + 1 < B.size() && !found; ++j) {
                    float t, u; if (!SegCross(A[i], A[i + 1], B[j], B[j + 1], t, u)) continue;
                    V3 X{ A[i].x + (A[i + 1].x - A[i].x) * t, 0, A[i].z + (A[i + 1].z - A[i].z) * t }; X.y = eng::TerrainHeight(X.x, X.z);
                    // pieces under 12 m are refused: a crossing that close to an end of a piece moves that joint onto the
                    // crossing (the route's vertical leg crossed the other one 1 m from its joint - skipped, refused)
                    auto nearEnd = [&](const InfPiece& p) { return hypotf(X.x - p.a.x, X.z - p.a.z) < 5 ? 0 : hypotf(X.x - p.b.x, X.z - p.b.z) < 5 ? 1 : -1; };
                    // (5 m: moving a joint 11 m onto a crossing shifted the same joint twice - two crossings 11 m apart,
                    // the route and its parallel line over another pair; cut pieces of 5..12 m are left to the game)
                    bool seen = false; for (auto& d : done) if (hypotf(d.x - X.x, d.z - X.z) < 3) seen = true;
                    if (seen) continue;
                    const int eP = nearEnd(P), eQ = nearEnd(Q);
                    if (eP >= 0 && eQ >= 0 && hypotf((eP ? P.b.x : P.a.x) - (eQ ? Q.b.x : Q.a.x), (eP ? P.b.z : P.a.z) - (eQ ? Q.b.z : Q.a.z)) < 0.5f) continue;   // already one joint
                    found = true;
                    // the later piece first (its index may shift when the earlier one is cut in the same list); its
                    // second half straight (at a crossroads the tangent it would continue is ambiguous)
                    if (eQ >= 0) InfMoveJoint(*lists[lj], m, eQ, X); else InfCutAt(*lists[lj], m, X, false, true);
                    if (eP >= 0) InfMoveJoint(*lists[li], k, eP, X); else InfCutAt(*lists[li], k, X, false, false);
                    done.push_back(X); g_infJoints.push_back(X);
                    if (splits < 12) Log("infrastructure: crossing at %.0f %.0f - line %d piece %zu (%s), line %d piece %zu (%s)", X.x, X.z, li + 1, k, eP >= 0 ? "joint moved" : "cut", lj + 1, m, eQ >= 0 ? "joint moved" : "cut");
                    ++splits;
                }
            }
        }
        if (!found) break;
    }
    // 2) roads of the game crossed in their middle: the half ending on the road is built from the crossing outwards
    std::vector<eng::NetPiece> NP; std::vector<eng::NetNode> NN; eng::ListNetPieces(0xf7a0, NP, NN);
    for (int li = 0; li < 2; ++li) {
        auto& L = *lists[li];
        for (size_t k = 0; k < L.size(); ++k) {
            const InfPiece P = L[k]; if (P.bridge || P.tunnel || P.join) continue;
            auto S = InfShapes(L); const auto& A = S[k]; bool cut = false;
            for (auto& np : NP) {
                for (size_t i = 0; i + 1 < A.size() && !cut; ++i) for (size_t j = 0; j + 1 < np.pts.size() && !cut; ++j) {
                    float t, u; if (!SegCross(A[i], A[i + 1], np.pts[j], np.pts[j + 1], t, u)) continue;
                    V3 X{ A[i].x + (A[i + 1].x - A[i].x) * t, 0, A[i].z + (A[i + 1].z - A[i].z) * t }; X.y = eng::TerrainHeight(X.x, X.z);
                    bool atNode = false; for (auto& nd : NN) if (hypotf(nd.p.x - X.x, nd.p.z - X.z) < 6) atNode = true;
                    if (hypotf(X.x - P.a.x, X.z - P.a.z) < 12 || hypotf(X.x - P.b.x, X.z - P.b.z) < 12) continue;
                    InfCutAt(L, k, X, !atNode, true); cut = true; ++game; g_infJoints.push_back(X);
                }
                if (cut) break;
            }
        }
    }
    if (splits || game) Log("infrastructure: crossings made junctions - %d of the route with itself / the parallel line, %d with roads of the game", splits, game);
    // pieces under 14 m (a zigzag left by the cuts beside a bridge end - refused, replay 2026-12-01) are merged into
    // a neighbour: the piece before takes its end (or, when that end is a crossing, the piece after takes its start)
    int merged = 0;
    for (auto* L : lists) for (size_t k = 0; k < L->size();) {
        InfPiece& p = (*L)[k];
        // (a 10.1 m one was refused too; one-lane roads: 12..14 m pieces refused in every round, 2026-12-04 - 20 m)
        const float minLen = g_infOneWay && g_infOneWayKind == 0 ? 20.0f : 14.0f;
        if (p.bridge || p.tunnel || p.join || hypotf(p.b.x - p.a.x, p.b.z - p.a.z) >= minLen) { ++k; continue; }
        auto isJoint = [&](const V3& q) { for (auto& j : g_infJoints) if (hypotf(j.x - q.x, j.z - q.z) < 1) return true; return false; };
        bool prevOk = k > 0 && hypotf((*L)[k - 1].b.x - p.a.x, (*L)[k - 1].b.z - p.a.z) < 0.5f && !(*L)[k - 1].bridge && !(*L)[k - 1].tunnel;
        bool nextOk = k + 1 < L->size() && hypotf((*L)[k + 1].a.x - p.b.x, (*L)[k + 1].a.z - p.b.z) < 0.5f && !(*L)[k + 1].bridge && !(*L)[k + 1].tunnel;
        // two arcs of one circle merged stay an arc (the inner parallel line's short arcs were all merged into straights:
        // the line ran in chords beside a smooth main line, user 2026-12-04)
        // (a piece takes in one short neighbour at most 40 m long in all: merged on and on, five arc pieces of a 98 deg
        // bend became one piece - built straight, a corner on the line, in game 2026-12-04)
        auto len2 = [](const V3& a, const V3& b) { return hypotf(b.x - a.x, b.z - a.z); };
        prevOk = prevOk && len2((*L)[k - 1].a, p.b) <= 40; nextOk = nextOk && len2(p.a, (*L)[k + 1].b) <= 40;
        if (prevOk && !isJoint(p.a)) { (*L)[k - 1].b = p.b; (*L)[k - 1].hb = p.hb; (*L)[k - 1].curve = (*L)[k - 1].curve && p.curve; }
        else if (nextOk && !isJoint(p.b)) { (*L)[k + 1].a = p.a; (*L)[k + 1].ha = p.ha; (*L)[k + 1].curve = (*L)[k + 1].curve && p.curve; }
        else { ++k; continue; }
        L->erase(L->begin() + k); ++merged;
    }
    if (merged) Log("infrastructure: %d short pieces merged into their neighbours", merged);
    // an arc whose start direction (the piece before it) is far off its chord turns round in a loop (a ring drawn by
    // the parallel line, replay 2026-12-01): an arc turning more than 70 deg in one piece is built straight
    int loops = 0;
    for (auto* L : lists) {
        V3 t{ 1, 0, 0 };
        for (size_t k = 0; k < L->size(); ++k) {
            InfPiece& p = (*L)[k]; float cx = p.b.x - p.a.x, cz = p.b.z - p.a.z, cl = std::max(0.01f, hypotf(cx, cz)); V3 ch{ cx / cl, 0, cz / cl };
            if (p.curve && k > 0) { float dev = acosf(std::clamp(t.x * ch.x + t.z * ch.z, -1.0f, 1.0f));   // half the arc's turn
                if (dev > 0.61f) { p.curve = false; ++loops; } }
            if (p.curve && k > 0) { float d = t.x * ch.x + t.z * ch.z; t = { 2 * d * ch.x - t.x, 0, 2 * d * ch.z - t.z }; } else t = ch;
        }
    }
    if (loops) Log("infrastructure: %d arcs turning over 70 deg in one piece built straight (they would loop)", loops);
}
// Embankments (user, 2026-12-01: "the joins with the bridges are not smooth but abrupt - raise the ground smoothly and
// then lay the road; the bridge is entered at 90 deg, everywhere"): the game lays a road piece on the ground whatever
// height it is given - only bridge pieces keep theirs - so an embankment piece planned 0 -> 10 m lay flat and the bridge
// stood 10 m up at its end, a wall between. Now the ground itself is raised (lowered for a cutting) along every such
// piece, the full road width, rising evenly, before the pieces are built; every piece then carries absolute heights.
static std::vector<eng::InstantJob> g_embJobs; static bool g_embWait = false; static DWORD g_embT = 0;
// a late retry (user's route 2026-12-04: a parallel piece refused in the build was accepted alone a while later - the
// game was still busy round the roads just built): 15 s after the queue ends its refused road pieces are queued once more
static std::vector<eng::InstantJob> g_lateQueued, g_lateJobs; static int g_lateState = 0, g_lateRound = 0; static DWORD g_lateT = 0;
// Refused route pieces are tried again after the build, up to six rounds (10 s .. 60 s apart). A stretch of the parallel
// line was refused during the build and 15 s after it; each later round built one or two more of it (5 -> 3 -> 1 in
// three rounds) and the rest built minutes later (in game 2026-12-04).
static const int kLateRounds = 6; static const DWORD kLateDelay[kLateRounds] = { 10000, 15000, 20000, 30000, 45000, 60000 };
static void QueueWithLateRetry(const std::vector<eng::InstantJob>& jobs) { eng::QueueInstant(jobs); g_lateQueued = jobs; g_lateState = 1; g_lateRound = 0; }
static void LateRetryTick() {
    if (g_lateState == 1 && !eng::InstantBusy()) {
        std::vector<int> codes; eng::InstantResults(codes); g_lateJobs.clear();
        for (size_t i = 0; i < g_lateQueued.size() && i < codes.size(); ++i) if (g_lateQueued[i].kind == 1 && codes[i] != 1) g_lateJobs.push_back(g_lateQueued[i]);
        g_lateState = g_lateJobs.empty() || g_lateRound >= kLateRounds ? 0 : 2; g_lateT = GetTickCount();
        if (g_lateState == 2) Log("late retry %d: %d refused road pieces again in %d s", g_lateRound + 1, (int)g_lateJobs.size(), (int)(kLateDelay[g_lateRound] / 1000));
        else if (!g_lateJobs.empty()) Log("late retry: %d road pieces still refused", (int)g_lateJobs.size());
    } else if (g_lateState == 2 && GetTickCount() - g_lateT > kLateDelay[g_lateRound] && !eng::InstantBusy()) {
        eng::QueueInstant(g_lateJobs); Log("late retry: %d pieces queued", (int)g_lateJobs.size());
        g_lateQueued = g_lateJobs; ++g_lateRound; g_lateState = 1;
    }
}
static void PieceShape(const V3& a, const V3& b, bool arc, const V3& t, int n, std::vector<V3>& out, V3& tEnd, float bendR = 0);
// The formation under a route (user, 2026-12-07, with photos: a flat bed under the road / railway, here a bank, there
// just levelled as in reality, flat top and a bit of flat shoulder, then the ground as it is). The grade line runs
// smoothly from joint to joint; every heightmap texel (~10 m) within kBedFlat of it is set to the grade, the ones beyond
// ease back to the natural ground (about 1:2). Texels under buildings and the game's other lines stay. Interchange
// pieces keep their designed heights.
static const float kBedFlat = 12.0f;
static std::vector<eng::InstantJob> g_tunnels, g_tunRest; static bool g_tunWait = false;   // tunnels built first, the rest after
struct BedSample { float x, z, dx, dz, y; }; static std::vector<BedSample> g_bedSamples;   // the grade at piece middles (test DistrictPlanner.bedcheck)
static void BuildBed(std::vector<eng::InstantJob>& jobs) {
    float ox = 0, oz = 0, step = 0;
    if (!eng::TerrainGrid(ox, oz, step)) { Log("bed: no terrain grid"); return; }
    std::vector<V3> other;      // roads, paths and rails already standing: their ground stays
    for (int mo : { 0xf7a0, 0xf968, 0xf908 }) {
        std::vector<std::vector<V3>> L; eng::ListNetLines(mo, L);
        for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) {
            const int n = std::max(1, (int)(hypotf(l[k + 1].x - l[k].x, l[k + 1].z - l[k].z) / 4));
            for (int q = 0; q <= n; ++q) other.push_back({ l[k].x + (l[k + 1].x - l[k].x) * q / n, 0, l[k].z + (l[k + 1].z - l[k].z) * q / n });
        }
    }
    auto nearLine = [&](float x, float z, float r) { for (auto& p : other) if (fabsf(p.x - x) < r && fabsf(p.z - z) < r && hypotf(p.x - x, p.z - z) < r) return true; return false; };
    // joints and their grade
    struct Node { float x, z, g, y; bool fixed = false; std::vector<int> to; };
    std::vector<Node> N; std::map<std::pair<int, int>, int> at;
    auto node = [&](const V3& p, float h) {
        const std::pair<int, int> key{ (int)lroundf(p.x), (int)lroundf(p.z) };
        auto f = at.find(key);
        if (f == at.end()) { f = at.emplace(key, (int)N.size()).first; const float g = eng::TerrainHeight(p.x, p.z); N.push_back({ p.x, p.z, g, g + h, nearLine(p.x, p.z, 15) }); }
        if (fabsf(h) > 0.5f) { N[f->second].y = N[f->second].g + h; N[f->second].fixed = true; }
        return f->second; };
    std::vector<std::pair<int, int>> ends(jobs.size(), { -1, -1 });
    for (size_t i = 0; i < jobs.size(); ++i) {
        const auto& j = jobs[i]; if (j.kind != 1) continue;
        const int a = node(j.a, j.ha), b = node(j.b, j.hb); ends[i] = { a, b };
        if (j.design) N[a].fixed = N[b].fixed = true;
        N[a].to.push_back(b); N[b].to.push_back(a);
        if (j.lineType == 10) N[a].fixed = N[b].fixed = true;
    }
    for (int it = 0; it < 12; ++it) for (auto& n : N) {       // smooth grade: a joint eases toward its neighbours, at most 5 m off the ground
        if (n.fixed || n.to.size() != 2) continue;
        const Node &p = N[n.to[0]], &q = N[n.to[1]];
        const float dp = std::max(1.0f, hypotf(p.x - n.x, p.z - n.z)), dq = std::max(1.0f, hypotf(q.x - n.x, q.z - n.z));
        n.y = std::clamp(0.5f * n.y + 0.5f * (p.y * dq + q.y * dp) / (dp + dq), n.g - 5.0f, n.g + 5.0f);
    }
    // the track out of a tunnel climbs 3.5 % at most (the parallel line's first piece rose 5.7 % from its portal: refused)
    for (auto& t : g_tunnels) if (t.mgr == 0xf908) for (const V3* q : { &t.a, &t.b }) {
        auto f = at.find({ (int)lroundf(q->x), (int)lroundf(q->z) }); if (f == at.end()) continue;
        for (int prev = -1, k = f->second, steps = 0; steps < 8; ++steps) {
            int nx = -1; for (int o : N[k].to) if (o != prev) nx = o;
            if (nx < 0) break;
            const float m = 0.035f * hypotf(N[nx].x - N[k].x, N[nx].z - N[k].z);
            N[nx].y = std::clamp(N[nx].y, N[k].y - m, N[k].y + m);
            prev = k; k = nx;
        }
    }
    // texel targets: the nearest point of the grade line decides
    struct Cell { float d, y; };
    std::map<std::pair<int, int>, Cell> cells;
    std::map<std::pair<int, int>, float> deck;      // under bridges: ground not above the deck
    V3 tPrev{ 0, 0, 0 }, endPrev{ 1e9f, 0, 1e9f }; int beds = 0;
    g_bedSamples.clear();
    for (size_t i = 0; i < jobs.size(); ++i) {
        auto& j = jobs[i]; if (j.kind != 1) continue;
        const float L = hypotf(j.b.x - j.a.x, j.b.z - j.a.z);
        std::vector<V3> shape; V3 tEnd;
        PieceShape(j.a, j.b, j.curve && hypotf(j.a.x - endPrev.x, j.a.z - endPrev.z) < 0.5f, tPrev, std::max(2, (int)(L / 3)), shape, tEnd, 0);
        tPrev = tEnd; endPrev = j.b;
        if (L < 1) continue;
        const float ya = N[ends[i].first].y, yb = N[ends[i].second].y; const int n = (int)shape.size() - 1;
        const bool bridge = j.lineType == 10;
        if (!bridge && n >= 2) { const V3& M = shape[n / 2]; const V3& M1 = shape[n / 2 + 1]; const float l = std::max(0.01f, hypotf(M1.x - M.x, M1.z - M.z));
            g_bedSamples.push_back({ M.x, M.z, (M1.x - M.x) / l, (M1.z - M.z) / l, ya + (yb - ya) * (n / 2) / (float)n }); }
        for (int k = 0; k <= n; ++k) {
            const float t = (float)k / std::max(1, n), y = ya + (yb - ya) * t; const V3& P = shape[k];
            const float reach = bridge ? 13.0f : kBedFlat + std::max(10.0f, 2 * fabsf(y - eng::TerrainHeight(P.x, P.z)) + 8);
            for (int cx = (int)ceilf((P.x - reach - ox) / step); cx <= (int)floorf((P.x + reach - ox) / step); ++cx)
                for (int cz = (int)ceilf((P.z - reach - oz) / step); cz <= (int)floorf((P.z + reach - oz) / step); ++cz) {
                    const float d = hypotf(ox + cx * step - P.x, oz + cz * step - P.z);
                    if (d > reach) continue;
                    if (bridge && j.mgr == 0xf908) continue;   // (digging under a rail bridge lowered the low banks and the game refused the bridge, a gap in the track, 2026-12-12)
                    if (bridge) {   // (clearance grows from 0.3 m at the abutment to 1.5 m 10 m in)
                        const float along = ((ox + cx * step - j.a.x) * (j.b.x - j.a.x) + (oz + cz * step - j.a.z) * (j.b.z - j.a.z)) / std::max(1.0f, L);
                        if (along < 3 || along > L - 3) continue;       // the bank behind an abutment stays
                        const float top = y - (0.3f + std::min(1.2f, std::min(t, 1 - t) * L / 8));
                        auto f = deck.emplace(std::make_pair(cx, cz), top); if (!f.second) f.first->second = std::min(f.first->second, top);
                    } else {
                        auto f = cells.emplace(std::make_pair(cx, cz), Cell{ d, y }); if (!f.second && d < f.first->second.d) f.first->second = { d, y };
                    }
                }
        }
        if (bridge) { j.ha = ya; j.hb = yb; j.absH = true; continue; }
        ++beds;
        if (fabsf(j.ha) > 0.5f || fabsf(j.hb) > 0.5f) { j.ha = ya; j.hb = yb; j.absH = true; } else j.ha = j.hb = 0;   // the game lays it on the levelled ground
    }
    std::vector<V3> lv; float fill = 0, cut = 0;
    auto put = [&](int cx, int cz, float y) {
        const float x = ox + cx * step, z = oz + cz * step, g = eng::TerrainHeight(x, z);
        if (fabsf(y - g) < 0.05f || eng::Occupied(x, z)) return;
        for (auto& t : g_tunnels) {     // the cover over a tunnel is not dug away
            const float L = std::max(1.0f, hypotf(t.b.x - t.a.x, t.b.z - t.a.z)), ux = (t.b.x - t.a.x) / L, uz = (t.b.z - t.a.z) / L;
            const float along = (x - t.a.x) * ux + (z - t.a.z) * uz;
            if (y < g && along > 2 && along < L - 2 && fabsf((x - t.a.x) * uz - (z - t.a.z) * ux) < 13) return;
        }
        fill = std::max(fill, y - g); cut = std::max(cut, g - y);
        lv.push_back({ x, y, z }); };
    for (auto& c : cells) {
        const float x = ox + c.first.first * step, z = oz + c.first.second * step, g = eng::TerrainHeight(x, z), d = c.second.d;
        float y = c.second.y;
        auto dk = deck.find(c.first);
        if (dk != deck.end()) { y = std::min(y, dk->second); deck.erase(dk); }   // a bank reaching under a bridge stays below it
        if (nearLine(x, z, 9) && (d > 5 || fabsf(y - g) > 1)) continue;     // another line's ground stays (never buried)
        if (d > 5 && g < 0) continue;                                       // and the water beside
        if (d <= kBedFlat) { put(c.first.first, c.first.second, y); continue; }
        const float w = std::max(10.0f, fabsf(y - g) * 2), f = 1 - (d - kBedFlat) / w;
        if (f > 0) put(c.first.first, c.first.second, g + (y - g) * f);
    }
    for (auto& c : deck) {      // ground rising into a bridge: cut down
        const float x = ox + c.first.first * step, z = oz + c.first.second * step;
        if (eng::TerrainHeight(x, z) > c.second + 0.1f && !nearLine(x, z, 9)) put(c.first.first, c.first.second, c.second);
    }
    Log("bed: %d pieces, %d joints, %d texels (fill up to %.1f m, cut up to %.1f m)", beds, (int)N.size(), (int)lv.size(), fill, cut);
    if (!lv.empty()) eng::QueueLevel(lv, true);
}
// test (every inftest): the planned route as drawn (arcs as built) in DistrictPlanner.route.txt, "line bridge x z x z ..."
// per piece (line 1 main, 2 parallel), and the turning per km of the main line (tools/route_draw.py draws it)
static void RouteDump(const char* tag) {
    FILE* f = _wfopen((GameDir() + L"DistrictPlanner.route.txt").c_str(), L"w"); if (!f) return;
    float turn = 0, len = 0; int rev = 0; float lastSign = 0;
    for (int ln = 0; ln < 3; ++ln) {
        const std::vector<InfPiece>& R = ln == 2 ? g_infMid : ln ? g_infRoute2 : g_infRoute;
        V3 tPrev{ 0, 0, 0 }, endPrev{ 1e9f, 0, 1e9f }; float prevDir = 1e9f;
        for (auto& p : R) {
            const bool cont = hypotf(p.a.x - endPrev.x, p.a.z - endPrev.z) < 0.5f;
            std::vector<V3> sh; V3 te; PieceShape(p.a, p.b, p.curve && cont, tPrev, 10, sh, te); tPrev = te; endPrev = p.b;
            fprintf(f, "%d %d", ln + 1, (int)(p.bridge || p.tunnel)); for (auto& w : sh) fprintf(f, " %.1f %.1f", w.x, w.z); fprintf(f, "\n");
            if (ln == 0) for (size_t k = 1; k < sh.size(); ++k) {
                const float seg = hypotf(sh[k].x - sh[k - 1].x, sh[k].z - sh[k - 1].z); if (seg < 0.1f) continue;
                const float d = atan2f(sh[k].z - sh[k - 1].z, sh[k].x - sh[k - 1].x); len += seg;
                if (prevDir < 1e8f) { const float t = remainderf(d - prevDir, 6.2831853f); turn += fabsf(t);
                    if (fabsf(t) > 0.002f) { const float sg = t > 0 ? 1.0f : -1.0f; if (lastSign != 0 && sg != lastSign) ++rev; lastSign = sg; } }
                prevDir = d; }
        }
    }
    fclose(f);
    Log("route %s: main line %.0f m, turning %.0f deg/km, %d changes of turning direction (%.1f per km)", tag, len, len > 1 ? turn * 57.3f / (len / 1000) : 0.0f, rev, len > 1 ? rev / (len / 1000) : 0.0f);
}
static void BuildWithEmbankments(std::vector<eng::InstantJob> jobs) {
    // One-lane roads (type 8) take no arcs of ours: their start direction (+0x328) points back or across the road
    // (logged 2026-12-04), and with any radius, a planned direction or a zeroed one the line ran in wiggles and hooks.
    // Each planned arc is built as straight chords of ~20 m along it (a piece up to 30 m: one straight).
    {   std::vector<eng::InstantJob> out; V3 tP{ 0, 0, 0 }, eP{ 1e9f, 0, 1e9f }; int split = 0;
        for (auto& j : jobs) {
            if (j.kind != 1) { out.push_back(j); continue; }
            const bool cont = !j.mgr && hypotf(j.a.x - eP.x, j.a.z - eP.z) < 0.5f;
            const float L = hypotf(j.b.x - j.a.x, j.b.z - j.a.z);
            std::vector<V3> sh; V3 tE;
            const int k = j.lineType == 8 && j.curve && cont && L > 30 ? std::max(2, (int)ceilf(L / 20)) : 1;
            PieceShape(j.a, j.b, j.curve && cont, tP, std::max(k, 2), sh, tE, 0);
            if (j.lineType == 8 && j.curve) {
                if (k == 1) { eng::InstantJob c = j; c.curve = false; out.push_back(c); }
                else for (int q = 0; q < k; ++q) {
                    eng::InstantJob c = j; c.curve = false;
                    c.a = sh[q]; c.b = sh[q + 1]; c.a.y = eng::TerrainHeight(c.a.x, c.a.z); c.b.y = eng::TerrainHeight(c.b.x, c.b.z);
                    c.ha = j.ha + (j.hb - j.ha) * q / k; c.hb = j.ha + (j.hb - j.ha) * (q + 1) / k;
                    c.noSnap = (q == 0 ? (j.noSnap & 1) : 0) | (q == k - 1 ? (j.noSnap & 2) : 0);
                    out.push_back(c);
                }
                if (k > 1) ++split;
            } else out.push_back(j);
            tP = tE; eP = j.b;
        }
        // and each one-lane piece is built from its far end back onto the node it continues: started on a node it took
        // that piece's direction and bent (a straight 35 m piece ran in an S, the line's end in a hook); started free it
        // is straight (traffic direction swapped with it)
        int rev = 0;
        for (auto& c : out) if (c.kind == 1 && c.lineType == 8) {
            std::swap(c.a, c.b); std::swap(c.ha, c.hb); c.noSnap = ((c.noSnap & 1) << 1) | ((c.noSnap & 2) >> 1);
            if (c.oneWay == 1) c.oneWay = 2; else if (c.oneWay == 2) c.oneWay = 1;
            ++rev; }
        if (split || rev) Log("embankments: %d one-lane arcs built as straight chords, %d one-lane pieces built from their far end", split, rev);
        jobs.swap(out);
    }
    // tunnels (type 20) go first, on the untouched ground: their ends need cover over them; levelling the approaches
    // first (or the whole tunnel: the old name test missed "rail_tunel" and dug a 40 m trench) got them refused
    std::vector<eng::InstantJob> tun, rest;
    for (auto& j : jobs) (j.kind == 1 && j.lineType == 20 ? tun : rest).push_back(j);
    if (!tun.empty()) {
        // a rail piece drawn TO a tunnel's end stands there unjoined, drawn FROM it it joins (in game 2026-12-08): the
        // track running into a portal is built from the portal outwards
        // shortcut: a stretch between two tunnels, or starting on a standing track, stays as it is
        std::vector<eng::NetPiece> P; std::vector<eng::NetNode> N; eng::ListNetPieces(0xf908, P, N);
        auto same = [](const V3& p, const V3& q, float r) { return hypotf(p.x - q.x, p.z - q.z) < r; };
        auto portal = [&](const V3& p) { for (auto& t : tun) if (same(p, t.a, 0.5f) || same(p, t.b, 0.5f)) return true; return false; };
        auto rail = [](const eng::InstantJob& j) { return j.kind == 1 && j.mgr == 0xf908; };
        int turned = 0;
        for (size_t i = 0, e = 0; i < rest.size(); i = e) {
            e = i + 1; if (!rail(rest[i])) continue;
            while (e < rest.size() && rail(rest[e]) && same(rest[e - 1].b, rest[e].a, 0.5f)) ++e;
            bool standing = false; for (auto& n : N) standing = standing || same(n.p, rest[i].a, 1.0f);
            if (standing || portal(rest[i].a) || !portal(rest[e - 1].b)) continue;
            std::reverse(rest.begin() + i, rest.begin() + e);
            for (size_t k = i; k < e; ++k) { auto& j = rest[k]; std::swap(j.a, j.b); std::swap(j.ha, j.hb); j.curve = true; j.noSnap = ((j.noSnap & 1) << 1) | ((j.noSnap & 2) >> 1); }
            ++turned;
        }
        if (turned) Log("embankments: %d rail stretches built from the tunnel portal outwards", turned);
        for (auto& j : tun) { j.ha += eng::TerrainHeight(j.a.x, j.a.z); j.hb += eng::TerrainHeight(j.b.x, j.b.z); j.absH = true; }
        g_tunnels = tun; g_tunRest = rest; g_tunWait = true; eng::QueueInstant(tun);
        Log("embankments: %d tunnels first, %d pieces after them", (int)tun.size(), (int)rest.size());
        return;
    }
    BuildBed(jobs); g_tunnels.clear();
    if (!eng::LevelPending()) { QueueWithLateRetry(jobs); return; }
    g_embJobs = jobs; g_embWait = true; g_embT = GetTickCount();
}
// Plan check (user 2026-12-05: "red roads in the plan where, on this ground, they will not be built - otherwise it is
// not clear what it will build"): a while after a plan stops changing, each of its pieces is put to the game's own
// test on the ground as it is (nothing built); the ones it would refuse are drawn bright red with a cross. Pieces on a
// raised / lowered bed and tunnels are not tested (the ground under them changes first); arcs as their chord.
static std::vector<std::pair<V3, V3>> g_planBad, g_planSegs; static int g_planState = 0; static size_t g_planHash = 0, g_planHashDone = 1; static DWORD g_planT = 0;
static int g_planChecked = 0;
static bool PlanBad(const V3& a, const V3& b) {
    for (auto& s : g_planBad) if ((hypotf(s.first.x - a.x, s.first.z - a.z) < 1 && hypotf(s.second.x - b.x, s.second.z - b.z) < 1) ||
                                  (hypotf(s.first.x - b.x, s.first.z - b.z) < 1 && hypotf(s.second.x - a.x, s.second.z - a.z) < 1)) return true;
    return false; }
struct IcPiece;
static void PlanJobsIc(std::vector<eng::InstantJob>& out);   // (interchange.inl)
static size_t PlanJobs(std::vector<eng::InstantJob>& jobs) {
    if (g_infOpen && !g_infRoute.empty() && g_infNet == 0) {
        const float sg = InfOwSign();
        for (int li = 0; li < 2; ++li) {
            const auto& L = li ? g_infRoute2 : g_infRoute; V3 prevEnd{ 1e9f, 0, 1e9f };
            for (auto& p : L) {
                if (p.join) continue;
                eng::InstantJob j; j.kind = 18;
                const InfKind& k = p.tunnel ? kInfRoadTunnels[g_infTunnelKind] : p.bridge ? kInfBridgeKinds[g_infBridgeKind] : kInfRoads[g_infKind];
                j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.a = p.a; j.b = p.b; j.ha = p.bridge ? p.ha : 0; j.hb = p.bridge ? p.hb : 0;
                if (!p.rev) j.noSnap = InfSnapMask(j.a, j.b, prevEnd, li ? &g_infRoute2 : &g_infRoute);
                prevEnd = j.b; InfOneWayJob(j, p, sg); j.oneWay = 0;
                // (not tested: tunnels, raised beds, and bridges - a bridge failed the test at the bank and then built
                // fine: crosses at every bridge end, user 2026-12-05)
                if (p.tunnel || p.bridge || fabsf(p.ha) > 0.5f || fabsf(p.hb) > 0.5f) j.kind = 0;
                jobs.push_back(j);
            }
        }
    }
    if (g_icOpen) PlanJobsIc(jobs);
    size_t h = jobs.size();
    for (auto& j : jobs) h = h * 1000003u + (size_t)(j.a.x * 10) * 31 + (size_t)(j.a.z * 10) * 17 + (size_t)(j.b.x * 10) * 7 + (size_t)(j.b.z * 10) + j.lineType;
    return h;
}
// a plan just built is not checked (its pieces stand there now - all would look refused)
static void PlanMarkBuilt() { std::vector<eng::InstantJob> jobs; g_planHash = g_planHashDone = PlanJobs(jobs); g_planBad.clear(); g_planChecked = 0; }
static void PlanProbeTick() {
    if (g_planState == 1) {
        if (eng::InstantBusy()) return;
        std::vector<int> codes; eng::InstantResults(codes); g_planBad.clear(); int bad = 0;
        for (size_t i = 0; i < g_planSegs.size() && i < codes.size(); ++i) if (codes[i] != 1) { g_planBad.push_back(g_planSegs[i]); ++bad; }
        g_planChecked = (int)g_planSegs.size(); g_planState = 0; g_planHashDone = g_planHash;
        Log("plan check: %d of %d pieces the game would refuse on this ground", bad, (int)g_planSegs.size());
        return;
    }
    if (g_lateState != 0 || g_embWait || g_tunWait || eng::InstantBusy()) return;
    std::vector<eng::InstantJob> jobs; const size_t h = PlanJobs(jobs);
    if (jobs.empty()) return;      // (the window closed: what was checked or just built stays so - reopened, a built road was drawn as refused)
    if (h != g_planHash) { g_planHash = h; g_planT = GetTickCount(); return; }       // changed: wait till it stays
    if (h == g_planHashDone || GetTickCount() - g_planT < 1200) return;
    g_planSegs.clear(); std::vector<eng::InstantJob> q;
    for (auto& j : jobs) if (j.kind == 18) { q.push_back(j); g_planSegs.push_back({ j.a, j.b }); }
    if (q.empty()) { g_planHashDone = h; g_planBad.clear(); return; }
    eng::QueueInstant(q); g_planState = 1;
}
static void EmbankmentTick() {
    PlanProbeTick();
    LateRetryTick();
    if (g_tunWait && !eng::InstantBusy()) { g_tunWait = false; BuildWithEmbankments(g_tunRest); g_tunRest.clear(); return; }
    if (!g_embWait || eng::LevelPending()) return;
    g_embWait = false; QueueWithLateRetry(g_embJobs);
    Log("embankments: ground ready after %lu ms, %d pieces queued", GetTickCount() - g_embT, (int)g_embJobs.size()); g_embJobs.clear();
}
static void InfBuild() {
    std::vector<eng::InstantJob> jobs;
    std::vector<eng::InstantJob> icJobs;
    g_infJoints.clear();
    std::vector<eng::InstantJob> selfIc;                // interchanges at the route's own crossings: built first, the route's
    // biarc joins then continue their line ends (the game takes an arc's start direction from the piece built there)
    // one-lane lines crossing themselves get an interchange even with the switch off: at grade the short links between
    // the crossings were refused in every round (user 2026-12-05: "auto interchange")
    const bool oneLane = g_infOneWay && g_infOneWayKind == 0 && g_infParallel;
    if ((g_infAutoIc || oneLane) && g_infNet == 0) IcAutoSelf(g_infRoute, g_infParallel ? &g_infRoute2 : nullptr, selfIc);
    if (g_infAutoIc && g_infNet == 0) IcAutoForRoute(g_infRoute, g_infParallel ? &g_infRoute2 : nullptr, icJobs);
    if (g_infNet == 0) InfSplitCrossings(g_infRoute, g_infRoute2);
    for (auto& st : g_infStationList) {                  // stations first: the track pieces then join their track ends
        eng::InstantJob j; j.kind = 0; j.type = catalog::All()[st.type].id; j.a = st.origin; j.rot = g_buildRotSign * st.ang;
        jobs.push_back(j);
    }
    const size_t nSt = jobs.size();
    jobs.insert(jobs.end(), selfIc.begin(), selfIc.end());
    // joining pieces first, drawn from the existing line: a rail piece then takes the track's tangent and bends off it
    // as a switch; a road piece starting on the middle of a road is split into a T (a piece ending there was refused)
    for (const auto* line : { &g_infRoute, &g_infRoute2 }) for (const auto& p : *line) if (p.join) {
        const bool rl = g_infNet == 1;
        const InfKind& k = rl ? kInfRails[g_infRailKind] : kInfRoads[g_infKind];
        eng::InstantJob j; j.kind = 1; j.mgr = rl ? 0xf908 : 0; j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.curve = rl;
        j.a = p.join == 1 ? p.a : p.b; j.b = p.join == 1 ? p.b : p.a;
        jobs.push_back(j);
    }
    V3 prevEnd{ 1e9f, 0, 1e9f };
    float owSign = InfOwSign();
    for (auto& p : g_infRoute) {
        if (p.join) continue;
        const bool rail = g_infNet == 1;
        const InfKind& k = p.tunnel ? (rail ? kInfRailTunnels[0] : kInfRoadTunnels[g_infTunnelKind])
                         : p.bridge ? (rail ? kInfRailBridges[g_infRailBridge] : kInfBridgeKinds[g_infBridgeKind])
                         : (rail ? kInfRails[g_infRailKind] : kInfRoads[g_infKind]);
        eng::InstantJob j; j.kind = 1; j.mgr = rail ? 0xf908 : 0; j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.a = p.a; j.b = p.b; j.ha = p.ha; j.hb = p.hb;
        j.curve = p.curve;        // rail: an arc continuing the previous piece, as the game's rail tool draws; road: the rounded corners
        if (p.rev) { std::swap(j.a, j.b); std::swap(j.ha, j.hb); j.curve = false; }   // ends in the middle of a game road: built from there
        if (!rail && !p.rev) j.noSnap = InfSnapMask(j.a, j.b, prevEnd, &g_infRoute);   // free route ends not snapped (it refused them within ~35 m of another road, 2026-12-01)
        prevEnd = j.b; j.retry = !rail;
        InfOneWayJob(j, p, owSign);
        jobs.push_back(j);
    }
    // "opposite direction": the line is drawn from its far end - only where direction matters (one-lane one-way road,
    // rail); the game refused every arc piece drawn backwards (in-game 2026-11-29: 5 of 5), so those arcs become
    // three straight chords
    const bool oneWay = g_infNet == 1 || kInfRoads[g_infKind].type == 8;
    const bool rev = g_infOpposite && oneWay && !(g_infOneWay && g_infParallel && g_infNet == 0);   // (one-way flag set instead)
    std::vector<InfPiece> par;
    for (size_t q = 0; q < g_infRoute2.size(); ++q) {
        InfPiece p = g_infRoute2[rev ? g_infRoute2.size() - 1 - q : q];
        if (rev) { std::swap(p.a, p.b); std::swap(p.ha, p.hb); }
        if (rev && p.curve && g_infNet == 0) {
            // the arc between a and b, tangent to the previous piece: approximated by its chord split in three, bowed
            // out by the arc's sagitta (the middle of the arc lies off the chord)
            V3 m{ (p.a.x + p.b.x) / 2, 0, (p.a.z + p.b.z) / 2 };
            const InfPiece& prev = par.empty() ? p : par.back();
            float tx = prev.b.x - prev.a.x, tz = prev.b.z - prev.a.z, tl = hypotf(tx, tz);
            float cx = p.b.x - p.a.x, cz = p.b.z - p.a.z, cl = hypotf(cx, cz);
            V3 q1 = p.a, q2 = p.b;
            if (tl > 0.1f && cl > 0.1f) {
                float sinA = (tx * cz - tz * cx) / (tl * cl), sag = cl / 2 * tanf(asinf(std::clamp(sinA, -0.99f, 0.99f)) / 2);
                float nx = -cz / cl, nz = cx / cl;
                q1 = { p.a.x + cx / 3 - nx * sag * 0.9f, 0, p.a.z + cz / 3 - nz * sag * 0.9f };
                q2 = { p.a.x + cx * 2 / 3 - nx * sag * 0.9f, 0, p.a.z + cz * 2 / 3 - nz * sag * 0.9f };
            }
            q1.y = eng::TerrainHeight(q1.x, q1.z); q2.y = eng::TerrainHeight(q2.x, q2.z); (void)m;
            InfPiece a1 = p, a2 = p, a3 = p; a1.b = q1; a2.a = q1; a2.b = q2; a3.a = q2;
            a1.curve = a2.curve = a3.curve = false; a1.hb = a2.ha = a2.hb = a3.ha = (p.ha + p.hb) / 2;
            if (cl >= 30) { par.push_back(a1); par.push_back(a2); par.push_back(a3); continue; }
            p.curve = false;
        }
        par.push_back(p);
    }
    prevEnd = { 1e9f, 0, 1e9f }; owSign = -owSign;
    for (size_t q = 0; q < par.size(); ++q) {               // the parallel line, after the main one
        InfPiece p = par[q]; const bool rail = g_infNet == 1;
        if (p.join) continue;
        const InfKind& k = p.tunnel ? (rail ? kInfRailTunnels[0] : kInfRoadTunnels[g_infTunnelKind])
                         : p.bridge ? (rail ? kInfRailBridges[g_infRailBridge] : kInfBridgeKinds[g_infBridgeKind])
                         : (rail ? kInfRails[g_infRailKind] : kInfRoads[g_infKind2 >= 0 ? g_infKind2 : g_infKind]);
        eng::InstantJob j; j.kind = 1; j.mgr = rail ? 0xf908 : 0; j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.a = p.a; j.b = p.b; j.ha = p.ha; j.hb = p.hb;
        j.curve = p.curve;
        if (p.rev) { std::swap(j.a, j.b); std::swap(j.ha, j.hb); j.curve = false; }   // ends in the middle of a game road: built from there
        if (!rail && !p.rev) j.noSnap = InfSnapMask(j.a, j.b, prevEnd, &g_infRoute2);   // free route ends not snapped (it refused them within ~35 m of another road, 2026-12-01)
        prevEnd = j.b; j.retry = !rail;
        InfOneWayJob(j, p, owSign);
        jobs.push_back(j);
    }
    if (g_infNet == 0 && g_infParallel) for (size_t q = 0; q < g_infMid.size(); ++q) {   // the track between the carriageways
        const InfKind& k = kInfRails[g_infRailKind];
        eng::InstantJob j; j.kind = 1; j.mgr = 0xf908; j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.a = g_infMid[q].a; j.b = g_infMid[q].b; j.curve = q > 0;
        jobs.push_back(j);
    }
    jobs.insert(jobs.end(), icJobs.begin(), icJobs.end());   // the interchanges after the route (their bridges over the roads)
    BuildWithEmbankments(jobs);
    char t[96]; snprintf(t, sizeof(t), T("В очереди %d кусков дороги"), (int)jobs.size()); g_infNote += "\n"; g_infNote += t;
    Log("infrastructure: %d road pieces queued", (int)jobs.size());
    PlanMarkBuilt();      // after the route got its last changes above: marked earlier, the built road was drawn as "refused"
}
// The plan drawn as the game builds it (user 2026-12-02: "your plan is crooked against what is built, the zone layer
// shows the road right"): an arc piece continues the direction the piece before it ends with - the circle from a, tangent
// t there, through b; its end direction is t mirrored on the chord. Points from a to b (n + 1), the end direction in tEnd.
static void PieceShape(const V3& a, const V3& b, bool arc, const V3& t, int n, std::vector<V3>& out, V3& tEnd, float bendR) {
    out.clear();
    // bendR > 0: the game's own arc piece - an arc of that radius from a until it heads for b, then straight (ramps: 25 m)
    if (arc && bendR > 0) {
        const float tl = hypotf(t.x, t.z), cx = b.x - a.x, cz = b.z - a.z;
        if (tl > 0.5f && hypotf(cx, cz) > 1) {
            const V3 tn{ t.x / tl, 0, t.z / tl }; const float side = tn.x * cz - tn.z * cx >= 0 ? 1.0f : -1.0f;   // +1: turns left
            const float ox = a.x - tn.z * bendR * side, oz = a.z + tn.x * bendR * side;   // centre
            const float dx = b.x - ox, dz = b.z - oz, d = hypotf(dx, dz);
            if (d > bendR + 0.5f) {
                // the tangent point: from the centre, (b - O) turned back by acos(R / d) against the turn
                const float al = atan2f(dz, dx) - side * acosf(bendR / d), a0 = atan2f(a.z - oz, a.x - ox);
                float da = al - a0; if (side > 0) { while (da < 0) da += 2 * kPi; } else { while (da > 0) da -= 2 * kPi; }
                const int na = std::max(1, n * 2 / 3), ns = std::max(1, n - na);
                for (int k = 0; k <= na; ++k) { float q = a0 + da * k / na; out.push_back({ ox + cosf(q) * bendR, 0, oz + sinf(q) * bendR }); }
                const V3 T = out.back();
                for (int k = 1; k <= ns; ++k) out.push_back({ T.x + (b.x - T.x) * k / ns, 0, T.z + (b.z - T.z) * k / ns });
                const float sl = std::max(0.01f, hypotf(b.x - T.x, b.z - T.z)); tEnd = { (b.x - T.x) / sl, 0, (b.z - T.z) / sl };
                return;
            }
        }
    }
    const float cx = b.x - a.x, cz = b.z - a.z, cl2 = cx * cx + cz * cz, cl = sqrtf(cl2);
    const float tl = hypotf(t.x, t.z), cr = tl > 0.5f ? (t.x * cz - t.z * cx) / tl : 0;
    if (!arc || cl < 1 || fabsf(cr) < 1e-3f * cl) {
        for (int k = 0; k <= n; ++k) out.push_back({ a.x + cx * k / n, 0, a.z + cz * k / n });
        tEnd = cl > 0.01f ? V3{ cx / cl, 0, cz / cl } : t; return;
    }
    const V3 tn{ t.x / tl, 0, t.z / tl };
    const float R = cl2 / (2 * cr);                                       // signed: centre left of t when > 0
    const float ox = a.x - tn.z * R, oz = a.z + tn.x * R;
    const float a0 = atan2f(a.z - oz, a.x - ox), a1 = atan2f(b.z - oz, b.x - ox);
    float da = a1 - a0; if (R > 0) { while (da <= 0) da += 2 * kPi; } else { while (da >= 0) da -= 2 * kPi; }
    for (int k = 0; k <= n; ++k) { float al = a0 + da * k / n; out.push_back({ ox + cosf(al) * fabsf(R), 0, oz + sinf(al) * fabsf(R) }); }
    const float d = (tn.x * cx + tn.z * cz) / cl; tEnd = { 2 * d * cx / cl - tn.x, 0, 2 * d * cz / cl - tn.z };
}
void InfDraw() {
    if (!g_infOpen || g_infPts.empty() || g_trafficTab) return;   // (the route preview would cover the traffic marks)
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (g_infRoute.empty()) {
        std::vector<V3> line;
        for (auto& p : g_infPts) { V3 w = p; w.y += 1; line.push_back(w); }
        DrawPolyline(dl, line, IM_COL32(90, 90, 90, 150), 2.0f);
    }
    if (!g_infRoute.empty()) for (auto& m : g_infMid) { V3 a = m.a, b = m.b; a.y += 1; b.y += 1; DrawPolyline(dl, { a, b }, IM_COL32(120, 75, 45, 255), 4.0f); }   // the track
    std::vector<InfPiece> drawn = g_infRoute; if (!g_infRoute.empty()) drawn.insert(drawn.end(), g_infRoute2.begin(), g_infRoute2.end());
    V3 tPrev{ 0, 0, 0 }, endPrev{ 1e9f, 0, 1e9f };
    for (auto& pc : drawn) {                  // pieces coloured by grade; raised ones orange
        const bool cont = hypotf(pc.a.x - endPrev.x, pc.a.z - endPrev.z) < 0.5f;
        std::vector<V3> shape; V3 tEnd; PieceShape(pc.a, pc.b, pc.curve && !pc.rev && cont, tPrev, 8, shape, tEnd); tPrev = tEnd; endPrev = pc.b;
        float g = fabsf((pc.b.y + pc.hb) - (pc.a.y + pc.ha)) / std::max(1.0f, hypotf(pc.b.x - pc.a.x, pc.b.z - pc.a.z));
        ImU32 col = pc.tunnel ? IM_COL32(150, 80, 200, 240) : pc.bridge ? IM_COL32(70, 140, 230, 240) : pc.ha < -1 || pc.hb < -1 ? IM_COL32(150, 110, 70, 240) : pc.ha > 1 || pc.hb > 1 ? IM_COL32(240, 150, 40, 240) : g > 0.08f ? IM_COL32(235, 120, 40, 240) : g > 0.04f ? IM_COL32(230, 210, 60, 240) : IM_COL32(70, 190, 80, 240);
        const bool refused = PlanBad(pc.a, pc.b); if (refused) col = IM_COL32(255, 20, 20, 255);   // the game would not take it
        std::vector<V3> seg;
        for (int k = 0; k <= 8; ++k) { V3 w = shape[k]; w.y = std::max(eng::TerrainHeight(w.x, w.z), pc.a.y + pc.ha + (pc.b.y + pc.hb - pc.a.y - pc.ha) * k / 8) + 1; seg.push_back(w); }
        DrawBand(dl, seg, g_infNet == 1 ? 4.5f : RoadDrawW(kInfRoads[g_infKind].type), (col & 0x00ffffff) | 0xc8000000);
        ImVec2 sp; V3 e = pc.b; e.y += pc.hb + 1; if (Proj(e, sp)) dl->AddCircleFilled(sp, 2.5f, IM_COL32(40, 40, 40, 255));
        if (refused) { V3 mw = shape[4]; mw.y = eng::TerrainHeight(mw.x, mw.z) + 2; ImVec2 c; if (Proj(mw, c)) {
            dl->AddCircleFilled(c, 9, IM_COL32(255, 255, 255, 230)); dl->AddLine({ c.x - 5, c.y - 5 }, { c.x + 5, c.y + 5 }, IM_COL32(220, 0, 0, 255), 3); dl->AddLine({ c.x - 5, c.y + 5 }, { c.x + 5, c.y - 5 }, IM_COL32(220, 0, 0, 255), 3); } }
    }
    for (auto& st : g_infStationList) {                  // station footprints
        const BuildingType& t = catalog::All()[st.type];
        V3 c[4]; ImVec2 sp[4]; bool ok = true;
        const float xs[4] = { -1, 1, 1, -1 }, zs[4] = { -1, -1, 1, 1 };
        for (int k = 0; k < 4; ++k) {
            float x = t.cx + xs[k] * t.sx / 2, z = t.cz + zs[k] * t.sz / 2;
            c[k] = { st.origin.x + cosf(st.ang) * x - sinf(st.ang) * z, 0, st.origin.z + sinf(st.ang) * x + cosf(st.ang) * z };
            c[k].y = eng::TerrainHeight(c[k].x, c[k].z) + 1; ok &= Proj(c[k], sp[k]);
        }
        if (ok) { dl->AddQuadFilled(sp[0], sp[1], sp[2], sp[3], IM_COL32(200, 70, 60, 120)); dl->AddQuad(sp[0], sp[1], sp[2], sp[3], IM_COL32(140, 30, 30, 255), 2); }
    }
    for (auto& p : g_infPts) { ImVec2 sp; if (Proj(p, sp)) dl->AddCircleFilled(sp, 6, IM_COL32(146, 45, 38, 255)); }
}
#include "traffic.inl"
static bool g_tfTabReq = false;
void InfPanel() {
    ImGui::SetNextWindowSize(ImVec2(500, 420), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(760, 110), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("##dp_infra", &g_infOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; } WrapText(); TitleVersion(false);
    ImGui::TextColored(ImVec4(0.57f, 0.18f, 0.15f, 1), "%s", T("Инфраструктура: дорога между точками"));
    // tabs (user 2026-12-02: "split the highway card at the top into the route and the interchanges")
    bool icTab = false;
    if (ImGui::BeginTabBar("##inftabs")) {
        if (ImGui::BeginTabItem(T("Трасса"), nullptr, 0)) ImGui::EndTabItem();
        if (ImGui::BeginTabItem(T("Развязки"), nullptr, g_icTabReq ? ImGuiTabItemFlags_SetSelected : 0)) { icTab = true; ImGui::EndTabItem(); }
        const bool was = g_trafficTab; g_trafficTab = false;
        if (ImGui::BeginTabItem(T("Трафик"), nullptr, g_tfTabReq ? ImGuiTabItemFlags_SetSelected : 0)) { g_trafficTab = true; if (!was) { g_tfPick = true; g_infPick = false; g_tfRead = 0; } ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
    g_icTabReq = g_tfTabReq = false;
    if (g_trafficTab) { if (g_icEmbedded) { g_icOpen = false; g_icEmbedded = false; } TfBody(); ImGui::End(); return; }
    if (icTab) { g_icOpen = true; g_icEmbedded = true; IcBody(); ImGui::End(); return; }
    if (g_icEmbedded) { g_icOpen = false; g_icEmbedded = false; }
    if (ImGui::Button(g_infPick ? T("Готово (ПКМ)") : T("Точки на карте"))) g_infPick = !g_infPick;
    FlowSameLine(BtnW(T("Очистить"), false)); if (ImGui::Button(T("Очистить"))) { g_infPts.clear(); g_infRoute.clear(); }
    FlowSameLine(BtnW(T("Убрать последнюю"), false)); if (!g_infPts.empty() && ImGui::Button(T("Убрать последнюю"))) { g_infPts.pop_back(); g_infRoute.clear(); }
    auto kindCombo = [](const char* label, int& cur, const InfKind* list, int n) {
        if (void* ic = Icon(list[cur].tool)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(26, 26)); FlowSameLine(); }
        ImGui::SetNextItemWidth(FitW(230));
        if (ImGui::BeginCombo(label, T(list[cur].name))) {
            for (int k = 0; k < n; ++k) {
                ImGui::PushID(k);
                if (void* ic = Icon(list[k].tool)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(24, 24)); FlowSameLine(); }
                if (ImGui::Selectable(T(list[k].name), k == cur, 0, ImVec2(0, 24))) cur = k;
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
    };
    {   const char* nets[2] = { T("дорога"), T("железная дорога") };
        if (void* ic = EdIcon(g_infNet ? "infrastructure_rails.png" : "infrastructure_roads.png")) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(26, 26)); FlowSameLine(); }
        ImGui::SetNextItemWidth(FitW(230)); if (ImGui::Combo(NL(T("сеть")), &g_infNet, nets, 2)) g_infRoute.clear(); }
    #define INF_N(a) (int)(sizeof(a) / sizeof(a[0]))
    if (g_infNet == 0) kindCombo(T("вид"), g_infKind, kInfRoads, INF_N(kInfRoads));
    else kindCombo(T("вид"), g_infRailKind, kInfRails, INF_N(kInfRails));
    if (ImGui::Checkbox(T("мосты через воду"), &g_infBridgeOn)) g_infRoute.clear();
    if (g_infBridgeOn) { if (g_infNet == 0) kindCombo(T("мост"), g_infBridgeKind, kInfBridgeKinds, INF_N(kInfBridgeKinds)); else kindCombo(T("мост"), g_infRailBridge, kInfRailBridges, INF_N(kInfRailBridges)); }
    if (ImGui::Checkbox(T("тоннели через холмы"), &g_infTunnelOn)) g_infRoute.clear();
    ImGui::SetItemTooltip("%s", T("Тоннель — прямой, от 80 м, там, где над путём не меньше 10 м земли и обход или подъём дороже. Порталы на 4 м ниже земли, подъезды к ним игра прокапывает сама."));
    if (g_infTunnelOn && g_infNet == 0) kindCombo(T("тоннель"), g_infTunnelKind, kInfRoadTunnels, INF_N(kInfRoadTunnels));
    if (g_infNet == 1) {
        ImGui::TextDisabled("%s", T("Ж/д: уклон режима × 0,35 (не больше 3,5 %), повороты плавнее."));
        if (ImGui::Checkbox(T("станции в промежуточных точках"), &g_infStations)) g_infRoute.clear();
        if (g_infStations) {
            const auto& types = InfStationTypes(); const auto& all = catalog::All();
            if (g_infStationType >= 0) if (void* ic = Icon(all[g_infStationType].id)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(26, 26)); FlowSameLine(); }
            ImGui::SetNextItemWidth(FitW(260));
            if (ImGui::BeginCombo(NL(T("станция")), g_infStationType >= 0 ? all[g_infStationType].name.c_str() : "-")) {
                for (int t : types) {
                    ImGui::PushID(t);
                    if (void* ic = Icon(all[t].id)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(24, 24)); FlowSameLine(); }
                    if (ImGui::Selectable(all[t].name.c_str(), t == g_infStationType, 0, ImVec2(0, 24))) { g_infStationType = t; g_infRoute.clear(); }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
        }
    }
    if (ImGui::Checkbox(T("примыкать к своей сети у концов"), &g_infJoin)) g_infRoute.clear();
    if (g_infNet == 0 && ImGui::Checkbox(T("сглаживать углы пути"), &g_infSmooth)) { g_infRoute.clear(); SettingsSave(); }
    ImGui::Checkbox(T("развязки на пересечениях"), &g_infAutoIc);
    ImGui::SetItemTooltip("%s", T("Где трасса пересекает сама себя — клеверный лист (средний, если не помещается — малый или ромб): более поздний участок идёт по мосту. С параллельным путём обе дороги двойные. Где прямой участок трассы пересекает построенную дорогу — ромб, трасса над дорогой по мосту."));
    if (ImGui::Checkbox(T("параллельный путь"), &g_infParallel)) { g_infRoute.clear(); SettingsSave(); }
    if (g_infParallel) { FlowSameLine(CheckW(T("встречное направление"))); if (ImGui::Checkbox(T("встречное направление"), &g_infOpposite)) SettingsSave(); }
    if (g_infParallel) ImGui::SetItemTooltip("%s", T("Параллельная линия строится от дальнего конца: для односторонних дорог и путей движение по ней идёт навстречу основной."));
    if (g_infParallel) {
        ImGui::Indent(); ImGui::SetNextItemWidth(std::min(140.0f, ImGui::GetContentRegionAvail().x * 0.45f));
        if (g_infNet == 1) {   // a railway has its own distance (the game takes tracks 3.5 m apart, tested 2026-12-11)
            if (ImGui::InputFloat(NL(T("расстояние между осями, м")), &g_infRailParDist, 0.5f, 1, "%.1f")) { g_infRailParDist = std::clamp(g_infRailParDist, kInfRailParallelMin, 100.0f); g_infRoute.clear(); SettingsSave(); }
        } else if (ImGui::InputFloat(NL(T("расстояние между осями, м")), &g_infParallelDist, 1, 5, "%.0f")) { g_infParallelDist = std::clamp(g_infParallelDist, kInfParallelMin, 200.0f); g_infRoute.clear(); SettingsSave(); }
        if (g_infNet == 1) ImGui::SetItemTooltip("%s", T("Для ж/д: игра принимает пути в 3,5 м друг от друга, в том числе на поворотах; обычно 4,5–5 м.")); else ImGui::SetItemTooltip("%s", T("Проверено в игре: ближе 22 м игра не даёт ставить вторую дорогу рядом с каждым изгибом и стыком первой — части пути не построятся. 10–14 м работает только для одиночных прямых кусков."));
        if (g_infNet == 0) {
            ImGui::SetNextItemWidth(FitW(220));
            if (ImGui::BeginCombo(NL(T("вид второй полосы")), g_infKind2 < 0 ? T("как основная") : T(kInfRoads[g_infKind2].name))) {
                if (ImGui::Selectable(T("как основная"), g_infKind2 < 0)) { g_infKind2 = -1; SettingsSave(); }
                for (int i = 0; i < (int)(sizeof(kInfRoads) / sizeof(kInfRoads[0])); ++i) if (kInfRoads[i].type < 8)
                    if (ImGui::Selectable(T(kInfRoads[i].name), g_infKind2 == i)) { g_infKind2 = i; SettingsSave(); }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("%s", T("Например, асфальт с трамваем: трамвай пойдёт только по одной стороне бульвара."));
            if (ImGui::Checkbox(T("ж/д между полосами"), &g_infMidRail)) { g_infRoute.clear(); SettingsSave(); }
            ImGui::SetItemTooltip("%s", T("Пути для настоящих поездов посередине. Проверено при расстоянии между осями от 16 м; на крутых поворотах рельсы могут не лечь."));
        }
        ImGui::Unindent();
    }
    if (g_infParallel && g_infNet == 0) OneWayUi(g_infOneWay, g_infOneWayKind, kInfRoads[g_infKind], "Основная линия и параллельная — каждая в свою сторону (правостороннее движение), съезды развязок на пересечениях — по ходу движения.");
    ImGui::SetItemTooltip("%s", T("Конец пути в 40 м от дороги переносится на неё (примыкание), в 60 м от стыка кусков ж/д — на этот стык (стрелка)."));
    ImGui::SetNextItemWidth(FitW(220));
    if (ImGui::BeginCombo(NL(T("режим")), T(kInfModes[g_infMode].name))) {
        for (int k = 0; k < 4; ++k) { if (ImGui::Selectable(T(kInfModes[k].name), k == g_infMode)) { g_infMode = k; g_infRoute.clear(); } ImGui::SetItemTooltip("%s", T(kInfModes[k].tip)); }
        ImGui::EndCombo();
    }
    ImGui::TextWrapped("%s", T(kInfModes[g_infMode].tip));
    {   // the route's choices kept between games (user 2026-12-04: a wooden bridge chosen - the settings file had none of it)
        static int last = -1; const int h = g_infKind * 7919 + g_infBridgeKind * 104729 + g_infMode * 31 + g_infTunnelKind * 131 + (int)g_infOneWay * 3 + g_infOneWayKind * 5 + (int)g_infBridgeOn * 11 + (int)g_infTunnelOn * 13 + (int)g_infJoin * 17;
        if (last >= 0 && h != last) SettingsSave();
        last = h; }
    ImGui::Text(T("Точек: %d"), (int)g_infPts.size());
    ImGui::BeginDisabled(g_infPts.size() < 2);
    if (ImGui::Button(T("Проложить путь"))) InfMakeRoute();
    FlowSameLine(BtnW(T("Другой вариант"), false));
    if (ImGui::Button(T("Другой вариант"))) { g_infSeed = g_infSeed * 1103515245u + 12345u; InfMakeRoute(); }
    ImGui::EndDisabled();
    FlowSameLine(BtnW(T("Построить"), false));
    ImGui::BeginDisabled(g_infRoute.empty() || eng::InstantBusy() || !eng::InstantSupported());
    if (ImGui::Button(T("Построить"))) InfBuild();
    ImGui::EndDisabled();
    if (!g_infNote.empty()) ImGui::TextWrapped("%s", g_infNote.c_str());
    ImGui::Separator();
    ImGui::TextWrapped("%s", T("Цвет: зелёный — ровно, жёлтый — до 8 %, рыжий — круче, оранжевый — насыпь, коричневый — выемка, синий — мост, фиолетовый — тоннель, ярко-красный с крестиком — игра на этой земле не построит."));
    if (g_planState == 1) ImGui::TextDisabled("%s", T("Проверка плана в игре…"));
    else if (g_planChecked > 0) { char t[160]; snprintf(t, sizeof(t), T("Проверено в игре: %d кусков, не построит: %d"), g_planChecked, (int)g_planBad.size());
        if (g_planBad.empty()) ImGui::TextDisabled("%s", t); else ImGui::TextColored(ImVec4(0.85f, 0.1f, 0.1f, 1), "%s", t); }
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
    ButtonGameIcon(dl, p, sz, pict == 0 ? "infrastructure_roads.png" : pict == 1 ? "tool_busstop.png" : pict == 3 ? "icon_graph.png" : pict == 4 ? "tool_terrain_demolish.png" : "system_map_settings.png", open, IM_COL32(146, 45, 38, 255));
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}
void SettingsPanel();
// test: DistrictPlanner.uitest = "tr <km> <passengers a day>" | "inf" | "set" | "off" - opens a panel (screenshots)
static void UiTestTick() {
    static DWORD last = 0; if (GetTickCount() - last < 1000) return; last = GetTickCount();
    {   std::wstring fb = GameDir() + L"DistrictPlanner.bedcheck";     // test: how flat the ground under the last built bed is
        if (GetFileAttributesW(fb.c_str()) != INVALID_FILE_ATTRIBUTES && DeleteFileW(fb.c_str())) {
            float across = 0, grade = 0, sum = 0; int n = 0, off = 0;
            for (auto& b : g_bedSamples) {
                const float gm = eng::TerrainHeight(b.x, b.z), gl = eng::TerrainHeight(b.x - b.dz * 6, b.z + b.dx * 6), gr = eng::TerrainHeight(b.x + b.dz * 6, b.z - b.dx * 6);
                across = std::max(across, fabsf(gl - gr)); grade = std::max(grade, fabsf(gm - b.y)); sum += fabsf(gm - b.y); ++n; off += fabsf(gm - b.y) > 0.5f;
            }
            Log("bedcheck: %d piece middles, ground across +-6 m differs up to %.2f m, off the grade up to %.2f m (mean %.2f, %d over 0.5 m)", n, across, grade, n ? sum / n : 0.0f, off);
        }
    }
    {   std::wstring fg = GameDir() + L"DistrictPlanner.goto";         // test: "x z" - the view flies there
        if (FILE* f = _wfopen(fg.c_str(), L"r")) { float x, z; int n = fscanf(f, "%f %f", &x, &z); fclose(f); DeleteFileW(fg.c_str()); if (n == 2) ViewGoTo(x, z); }
    }
    {   std::wstring fl = GameDir() + L"DistrictPlanner.lang";           // test: "de" - switch the interface language
        if (FILE* f = _wfopen(fl.c_str(), L"r")) { char c[8] = ""; int n = fscanf(f, "%7s", c); fclose(f);
            if (DeleteFileW(fl.c_str()) && n == 1) { i18n::SetLang(i18n::FromCode(c)); Log("lang %s", i18n::Code(i18n::lang)); } }
    }
    {   std::wstring fh = GameDir() + L"DistrictPlanner.hprobe";      // test: "x z dx n" - ground heights along x
        if (FILE* f = _wfopen(fh.c_str(), L"r")) { float x, z, dx; int n; int k = fscanf(f, "%f %f %f %d", &x, &z, &dx, &n); fclose(f); DeleteFileW(fh.c_str());
            if (k == 4) { std::string o; char b[32]; for (int i = 0; i < n && i < 200; ++i) { snprintf(b, sizeof(b), " %.1f", eng::TerrainHeight(x + dx * i, z)); o += b; } Log("hprobe %.0f %.0f step %.0f:%s", x, z, dx, o.c_str()); } }
    }
    {   std::wstring fl = GameDir() + L"DistrictPlanner.tooldump";       // debug: "name name ..." - tool records (engine.cpp)
        if (FILE* f = _wfopen(fl.c_str(), L"r")) {
            std::vector<std::string> w; char b[128]; while (fscanf(f, "%127s", b) == 1) { std::string x = b; for (auto& c : x) c = (char)tolower((unsigned char)c); w.push_back(x); }
            fclose(f); DeleteFileW(fl.c_str()); eng::DumpToolRecords(w);
        }
    }
    {   std::wstring fl = GameDir() + L"DistrictPlanner.pathtest1";     // test: "x1 z1 x2 z2" - one gravel footpath piece (world)
        if (FILE* f = _wfopen(fl.c_str(), L"r")) {
            float c4[4]; int k = fscanf(f, "%f %f %f %f", &c4[0], &c4[1], &c4[2], &c4[3]); fclose(f);
            if (!eng::InstantBusy() && DeleteFileW(fl.c_str()) && k == 4) {
                eng::InstantJob j; j.kind = 2; j.lineType = 0; j.a = { c4[0], 0, c4[1] }; j.b = { c4[2], 0, c4[3] };
                eng::QueueInstant({ j });
                Log("pathtest1: %.1f %.1f -> %.1f %.1f", c4[0], c4[1], c4[2], c4[3]);
            }
        }
    }
    {   std::wstring fl = GameDir() + L"DistrictPlanner.linetest";     // test: "mgr type sub tool x1 z1 x2 z2 [ha hb]" - one line piece
        if (FILE* f = _wfopen(fl.c_str(), L"r")) {
            int mgr = 0, ty = 0, sub = 0, curve = 0; char tool[64] = ""; float x1, z1, x2, z2, ha = 0, hb = 0;
            int k = fscanf(f, "%x %d %d %63s %f %f %f %f %f %f %d", &mgr, &ty, &sub, tool, &x1, &z1, &x2, &z2, &ha, &hb, &curve); fclose(f);
            if (!eng::InstantBusy() && DeleteFileW(fl.c_str()) && k >= 8) {
                eng::InstantJob j; j.kind = 1; j.mgr = mgr == 0xf7a0 ? 0 : mgr; j.lineType = ty; j.sub = sub; j.type = tool;
                j.a = { x1, 0, z1 }; j.b = { x2, 0, z2 }; j.ha = ha; j.hb = hb; j.curve = curve != 0;
                eng::QueueInstant({ j });
                Log("linetest: mgr 0x%x type %d sub %d '%s' %.0f %.0f -> %.0f %.0f h %.1f %.1f", mgr, ty, sub, tool, x1, z1, x2, z2, ha, hb);
            }
        }
    }
    // DistrictPlanner.inftest: "mode build seed dx1 dz1 dx2 dz2 [...]" - points relative to the view centre, routed,
    // built when build is 1
    {   std::wstring fi = GameDir() + L"DistrictPlanner.inftest";
        if (FILE* f = _wfopen(fi.c_str(), L"r")) {
            int mode = 0, build = 0; unsigned seed = 1; std::vector<float> v; float x;
            if (fscanf(f, "%d %d %u", &mode, &build, &seed) == 3) while (fscanf(f, "%f", &x) == 1) v.push_back(x);
            if (mode >= 3000) { mode -= 3000; g_infOneWay = true; g_infOneWayKind = 1; }   // mode + 3000: one-way, two lanes with arrows
            if (mode >= 1000) { mode -= 1000; g_infAutoIc = true; }   // mode + 1000: interchanges at crossings
            fclose(f);
            V3 c;
            if (!eng::InstantBusy() && ViewCentre(c) && DeleteFileW(fi.c_str())) {
                g_infMode = std::clamp(mode % 10, 0, 3); g_infNet = mode >= 10 ? 1 : 0; /* mode + 10 = rail */ g_infSeed = seed; g_infPts.clear(); g_infOpen = true;
                const bool absPts = mode >= 100;                  // mode + 100: the points are world coordinates (replaying a user's route)
                if (absPts) { g_infMode = std::clamp(mode % 10, 0, 3); g_infNet = (mode % 100) >= 10 ? 1 : 0; }
                for (size_t k = 0; k + 1 < v.size(); k += 2) { V3 p{ (absPts ? 0 : c.x) + v[k], 0, (absPts ? 0 : c.z) + v[k + 1] }; p.y = eng::TerrainHeight(p.x, p.z); g_infPts.push_back(p); }
                SettingsLoad();                                   // test: the parallel / smoothing choices from the file
                if (g_infStationsCfg >= 0) g_infStations = g_infStationsCfg != 0;
                InfMakeRoute(); RouteDump("planned");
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
    else if (c == "inf") g_infOpen = true; else if (c == "tf") { g_infOpen = true; g_tfTabReq = true; } else if (c == "ictab") g_icOpenReq = true; else if (c == "set") g_setOpen = true; else if (c == "park") g_parkOpen = true;
    else if (c == "off") { g_trOpen = g_infOpen = g_setOpen = false; g_icCloseReq = true; }
    Log("uitest: %s", w);
}

static void InfSettingsWrite(FILE* f) { fprintf(f, "tfArrows %d\ninfKind2 %d\ninfMidRail %d\n", (int)g_tfArrows, g_infKind2, (int)g_infMidRail);
    fprintf(f, "infKind %d\ninfBridgeKind %d\ninfMode %d\ninfTunnelKind %d\ninfOneWay %d\ninfOneWayKind %d\ninfBridgeOn %d\ninfTunnelOn %d\ninfJoin %d\n",
        g_infKind, g_infBridgeKind, g_infMode, g_infTunnelKind, (int)g_infOneWay, g_infOneWayKind, (int)g_infBridgeOn, (int)g_infTunnelOn, (int)g_infJoin);
}
static bool InfSettingsRead(const std::string& key, float v) { if (key == "tfArrows") { g_tfArrows = v != 0; return true; }
    if (key == "infKind2") { g_infKind2 = std::clamp((int)v, -1, (int)INF_N(kInfRoads) - 1); return true; }
    if (key == "infMidRail") { g_infMidRail = v != 0; return true; }
    const int i = (int)v;
    if (key == "infKind") g_infKind = std::clamp(i, 0, (int)INF_N(kInfRoads) - 1);
    else if (key == "infBridgeKind") g_infBridgeKind = std::clamp(i, 0, (int)INF_N(kInfBridgeKinds) - 1);
    else if (key == "infMode") g_infMode = std::clamp(i, 0, 3);
    else if (key == "infTunnelKind") g_infTunnelKind = std::clamp(i, 0, (int)INF_N(kInfRoadTunnels) - 1);
    else if (key == "infOneWay") g_infOneWay = i != 0;
    else if (key == "infOneWayKind") g_infOneWayKind = std::clamp(i, 0, 1);
    else if (key == "infBridgeOn") g_infBridgeOn = i != 0;
    else if (key == "infTunnelOn") g_infTunnelOn = i != 0;
    else if (key == "infJoin") g_infJoin = i != 0;
    else return false;
    return true;
}

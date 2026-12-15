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
// the shortest-way mode's limits, the player's own (user 2026-12-12: "cut a lot so the way is shorter", with sliders)
static float g_infShortGrade = 15, g_infShortRailGrade = 5, g_infShortCut = 30;   // %, %, m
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
// rail bridges by look (0 truss, 1 red truss, 2 struts, 3 viaduct): plain, with overhead wire (_t), metro (no plain
// truss for metro); type / sub read from the game's tool records (+0x2c0 / +0x2c4, tooldump 2026-12-12)
static const InfKind kInfRailBridges[] = {
    { "rail_bridge", "ж/д мост: ферма", 10, 0 }, { "rail_bridge_new1", "ж/д мост: красная ферма", 10, 1 },
    { "rail_bridge_new2", "ж/д мост: на раскосах", 10, 2 }, { "rail_bridge_curved", "ж/д мост: виадук", 10, 3 },
    { "rail_bridge_t", "ж/д мост: ферма, с контактной сетью", 10, 20 }, { "rail_bridge_new1_t", "ж/д мост: красная ферма, с контактной сетью", 10, 21 },
    { "rail_bridge_new2_t", "ж/д мост: на раскосах, с контактной сетью", 10, 22 }, { "rail_bridge_curved_t", "ж/д мост: виадук, с контактной сетью", 10, 23 },
    { "rail_bridge_metro_new1", "мост метро: красная ферма", 10, 51 }, { "rail_bridge_metro_new2", "мост метро: на раскосах", 10, 52 },
    { "rail_bridge_metro_curved", "мост метро: виадук", 10, 53 },
};
static const InfKind kInfRoadTunnels[] = { { "road_tunel", "тоннель", 20, 0 }, { "road_tunel_e", "тоннель с освещением", 20, 1 } };
static const InfKind kInfRailTunnels[] = { { "rail_tunel", "ж/д тоннель", 20, 0 }, { "rail_tunel_metro", "тоннель метро", 20, 21 } };
const float kInfPortal = -1.2f;                 // tunnel ends: metres under the ground
static int g_infNet = 0, g_infRailKind = 1, g_infRailBridge = 0, g_infTunnelKind = 0;
static bool g_infTunnelOn = true;
static bool InfMetro() { return strstr(kInfRails[g_infRailKind].tool, "metro") != nullptr; }
static bool InfElectric() { return strstr(kInfRails[g_infRailKind].tool, "eletric") != nullptr; }
// the bridges that suit the chosen track (metro / overhead wire / plain); the chosen look kept across them
static void InfRailBridgeRange(int& first, int& count) { first = InfMetro() ? 8 : InfElectric() ? 4 : 0; count = InfMetro() ? 3 : 4; }
static const InfKind& InfRailBridge() { int f, n; InfRailBridgeRange(f, n); const int look = std::clamp(g_infRailBridge, 0, 3); return kInfRailBridges[f + (n == 3 ? std::max(0, look - 1) : look)]; }
static const InfKind& InfRailTunnel() { return kInfRailTunnels[InfMetro() ? 1 : 0]; }
// Rail stations (user, 2026-11-28): a station stands at every intermediate point of a rail route, along the chord of
// its neighbours; its track runs through the building (RAIL_ALLOWPASS pairs: small passenger station x -20.3 .. 19.5 at
// z = +-3), the route is led to its two track ends by straight pieces 40 m long. Junctions: a route end within 40 m of a
// road (60 m of a joint of rail pieces) is moved onto it; the joining piece is built first, from the existing line.
static bool g_infStations = true, g_infJoin = true; static int g_infStationType = -1;
static bool g_infSignals = false; static float g_infBlock = 400;   // rail signals along the built track, block length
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
// a metro track takes metro stations, other tracks the railway ones (ids metro_*)
static bool InfStationSuits(int t) { return (catalog::All()[t].id.rfind("metro", 0) == 0) == InfMetro(); }
static void InfPickStation() {
    if (g_infStationType >= 0 && InfStationSuits(g_infStationType)) return;
    g_infStationType = -1;
    for (int t : InfStationTypes()) if (InfStationSuits(t) && (g_infStationType < 0 || catalog::All()[t].id == "rail_station_passanger_small")) g_infStationType = t;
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
struct InfPiece { V3 a, b; float ha, hb; bool bridge = false, tunnel = false; int join = 0; bool curve = false; bool rev = false; V3 sd{ 0, 0, 0 }, ed{ 0, 0, 0 };
    float th0 = 1e9f, th1 = 1e9f; V3 va{ 0, 0, 0 }, vb{ 0, 0, 0 }; };   // th0/th1: the search's TRUE headings at a and b (valid while the ends stay at va/vb) - the chord-reflection chain of InfShapes started every run "straight" and put every later bend on another circle (user 2026-12-14)   // sd: the heading an arc starts with when it is BUILT (the game found no tangent: see InstantJob::sdx)   // rev: built from b to a (straight) - it ends in the middle of a game road   // curve: an arc continuing the previous piece   // join: 1 a, 2 b lies on an existing track
// a boulevard: the second carriageway may be of its own kind (tram on one side only) and a railway for trains may run
// between the two (the game has no road with rails in it; two roads and a track side by side it takes, 16 m apart on)
static std::vector<InfPiece> g_infMid; static int g_infKind2 = -1; static bool g_infMidRail = false;
// the least distance between the axes of the two lines (in game 2026-12-11, one tight S-bend each: 18 m - road and rail between
// the lanes 0 refused of 193; 16 m - 9 of 166; 13 m with the rail between - 17 of 76 rail pieces): the two lines of a bend need the room
static const float kInfParallelMin = 12.0f;   // (the game's own least, user 2026-12-12; with the railway between: 18)
static const float kInfRailParallelMin = 6.0f;   // rail: the user's least distance (2026-12-12); the game itself took 3.5 m
// One arc piece (user 2026-12-14: a turn whole, no joint inside it). The game builds a single 180 deg arc of 470 m as a true circle,
// rail and road alike (arcone test, flat ground), but in routes its pieces of 80 m and more were refused: 0 of 286 under 80 m of chord,
// 5 of 27 at 80-120 m, 3 of 12 at 120-160, 3 of 8 over 200 (ten-point railway, in game, even on flat ground). So a turn is one piece
// up to this size, equal parts above it
static inline float InfArcMaxTurn() { return g_infNet == 1 ? 1.57f : 1.75f; }
static inline float InfArcMaxLen() { return g_infNet == 1 ? 90.0f : 90.0f; }
static float g_infForceD = 0;   // railway: the distance the search is run again with, when its first result has bridges or tunnels (set in InfRouteDone)
static inline float InfPD() { if (g_infNet == 1 && g_infForceD > 0) return std::max(g_infForceD, g_infRailParDist); return g_infNet == 1 ? g_infRailParDist : g_infMidRail ? std::max(g_infParallelDist, 18.0f) : g_infParallelDist; }   // the distance of the network being planned
static int g_infStationsSkipped = 0;   // stations of the last plan left out for want of level ground
static std::vector<InfPiece> g_infRoute, g_infRoute2; static float g_infLen = 0, g_infMaxGrade = 0; static int g_infRaised = 0, g_infBridges = 0, g_infTunnels = 0, g_infCuts = 0;
// Water (without bridges the route goes round it): the game has one water level for the whole map at height 0 (measured across a river: banks 3.8 m, bed -6 m,
// the shore line at 0..0.3 m); ground under 0.5 m is water, crossed by a bridge piece from bank to bank.
const float kInfWater = 0.5f;
struct InfModeDef { const char* name; const char* tip; float maxGrade, slopeW, turnW, roadW, noise, waterW, tunnelW, maxCut, rMin; };   // maxCut: cut and fill, m
static const InfModeDef kInfModes[] = {
    { "баланс", "Уклон до 8 %, умеренные повороты, мосты там, где обход намного длиннее.", 0.08f, 25, 4, 1.5f, 0.05f, 6, 2, 6, 45 },
    { "экономия", "Меньше насыпей и мостов: держится рельефа, уклон до 10 %, обходит воду, даже если дорога выходит длиннее.", 0.10f, 60, 2, 1.2f, 0.04f, 25, 5, 4, 35 },
    { "кратчайший", "Почти прямо: уклон до 15 %, мосты через воду без обходов, обходы только вокруг зданий.", 0.15f, 4, 1, 1.0f, 0.03f, 1.5f, 1, 10, 40 },
    { "по ландшафту", "Уклон до 5 %, вдоль склонов и серпантином, плавные изгибы — для гор и живописных дорог.", 0.05f, 120, 0.5f, 2.0f, 0.06f, 10, 4, 3, 50 },
    { "напролом", "Самый короткий путь: холмы срезаются, низины засыпаются; насколько круто и глубоко — ползунками ниже.", 0.15f, 2, 1, 0.5f, 0.0f, 1, 0.5f, 12, 30 },
};
static void InfRouteTick();
void InfPicking() {
    InfRouteTick();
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
// what already stands on the map, read once per route (user 2026-12-12: "it does not see roads and houses and lays over
// them"): the footprints of buildings (catalogue size, the game's position and turn) and the lines of every network
struct InfObstacles {
    struct House { float x, z, c, s, x0, x1, z0, z1; };          // position, cos / sin of the yaw, rectangle in model axes
    std::vector<House> houses;
    std::vector<std::pair<PathSeg, unsigned char>> lines;       // 2: road or track, 4: wires, pipes, paths, conveyors
    std::vector<V3> poles;                                      // piece ends of wires and pipes: their supports
};
static InfObstacles InfReadObstacles() {
    InfObstacles o;
    std::vector<eng::WorldBld> world; eng::ListBuildings(world);
    const auto& all = catalog::All(); std::map<std::string, int> byId; for (size_t t = 0; t < all.size(); ++t) byId[all[t].id] = (int)t;
    for (auto& w : world) {
        InfObstacles::House h{ w.pos.x, w.pos.z, cosf(w.yaw), sinf(w.yaw), -14, 14, -14, 14 };   // (unknown kind: 28 m square)
        auto it = byId.find(w.id);
        if (it != byId.end() && all[it->second].sx > 1 && all[it->second].sz > 1) { const BuildingType& t = all[it->second]; h.x0 = t.cx - t.sx / 2; h.x1 = t.cx + t.sx / 2; h.z0 = t.cz - t.sz / 2; h.z1 = t.cz + t.sz / 2; }
        o.houses.push_back(h);
    }
    for (int mo : { 0xf7a0, 0xf908, 0xf968, 0xf7a8, 0xf800, 0xf858, 0xf8b0, 0xf9c0, 0xfa18, 0xfa20, 0xfa98, 0xfaf0 }) {
        std::vector<std::vector<V3>> L; eng::ListNetLines(mo, L);
        const unsigned char kind = mo == 0xf7a0 || mo == 0xf908 ? 2 : 4;
        for (auto& l : L) {
            for (size_t k = 0; k + 1 < l.size(); ++k) {
                if (fabsf(l[k].x) > 20000 || fabsf(l[k].z) > 20000 || hypotf(l[k + 1].x - l[k].x, l[k + 1].z - l[k].z) > 2000) continue;
                o.lines.push_back({ { l[k].x, l[k].z, l[k + 1].x, l[k + 1].z }, kind });
            }
            if (mo >= 0xfa00 && !l.empty()) { o.poles.push_back(l.front()); o.poles.push_back(l.back()); }
        }
    }
    Log("infrastructure: on the map %d buildings, %d line segments, %d supports", (int)o.houses.size(), (int)o.lines.size(), (int)o.poles.size());
    return o;
}
// metres of the planned lines lying on a building or riding along another line (checked on the exact footprints; 0 is right)
static void InfOverlaps(const InfObstacles& o, const std::vector<rc::Stop>& stops) {
    int onHouse = 0, along = 0;
    for (const auto* L : { &g_infRoute, &g_infRoute2 }) for (const auto& p : *L) {
        const float dx = p.b.x - p.a.x, dz = p.b.z - p.a.z, len = hypotf(dx, dz); const int n = std::max(1, (int)(len / 5));
        for (int k = 0; k < n; ++k) {
            const float x = p.a.x + dx * (k + 0.5f) / n, z = p.a.z + dz * (k + 0.5f) / n;
            for (auto& h : o.houses) { const float ex = x - h.x, ez = z - h.z, mx = h.c * ex - h.s * ez, mz = h.s * ex + h.c * ez;
                if (mx > h.x0 && mx < h.x1 && mz > h.z0 && mz < h.z1) { onHouse += 5; break; } }
            bool atPoint = false; for (auto& s : stops) atPoint = atPoint || hypotf(x - s.x, z - s.z) < 45;
            if (atPoint || len < 1) continue;
            for (auto& l : o.lines) { float u, v; if (SegDist(l.first, x, z, &u, &v) > 6) continue;
                const float lx = l.first.u2 - l.first.u1, lz = l.first.v2 - l.first.v1, ll = std::max(0.1f, hypotf(lx, lz));
                if (fabsf(dx * lx + dz * lz) / (len * ll) > 0.87f) { along += 5; break; } }
        }
    }
    Log("infrastructure: overlaps: on buildings %d m, along other lines %d m", onHouse, along);
}
// the map round one leg for route_core.h: ground, what stands there closed or marked (and for rail: road bends closed)
static void InfGrid(rc::Grid& g, const std::vector<rc::Pose>& P, const std::vector<PathSeg>& roads, const InfObstacles& ob, bool rail, const rc::Grid& map) {
    float lx = 1e9f, lz = 1e9f, hx = -1e9f, hz = -1e9f; for (auto& p : P) { lx = std::min(lx, p.x); lz = std::min(lz, p.z); hx = std::max(hx, p.x); hz = std::max(hz, p.z); }
    const float margin = std::max(700.0f, 0.6f * hypotf(hx - lx, hz - lz));
    g.x0 = lx - margin; g.z0 = lz - margin;
    const float wx = hx + margin - g.x0, wz = hz + margin - g.z0;
    g.cell = std::max(10.0f, sqrtf(wx * wz / 1000000.0f));      // very long legs: coarser
    g.W = (int)(wx / g.cell) + 2; g.H = (int)(wz / g.cell) + 2;
    g.h.resize((size_t)g.W * g.H); g.f.assign(g.h.size(), 0);
    for (int j = 0; j < g.H; ++j) for (int i = 0; i < g.W; ++i) {
        const float x = g.x0 + i * g.cell, z = g.z0 + j * g.cell; const size_t c = (size_t)j * g.W + i;
        g.h[c] = map.at(x, z);
        // past about 8000 m the game builds nothing (in game 2026-12-12: a track ran out to z 7988 and stopped)
        if (fabsf(x) > 7990 || fabsf(z) > 7990) g.f[c] = 1;   // (the buildings: from the list below)
    }
    auto mark = [&](float x, float z, unsigned char bit, int r) {
        const int ci = (int)lroundf((x - g.x0) / g.cell), cj = (int)lroundf((z - g.z0) / g.cell);
        for (int j = cj - r; j <= cj + r; ++j) for (int i = ci - r; i <= ci + r; ++i) if (i >= 0 && j >= 0 && i < g.W && j < g.H) g.f[(size_t)j * g.W + i] |= bit;
    };
    // buildings, with room for the road's half width and a verge
    const float room = (rail ? 3.0f : 5.0f) + 4 + 0.5f * g.cell;
    for (auto& h : ob.houses) {
        const float R = hypotf(std::max(fabsf(h.x0), fabsf(h.x1)), std::max(fabsf(h.z0), fabsf(h.z1))) + room;
        if (h.x + R < g.x0 || h.z + R < g.z0 || h.x - R > g.x0 + g.W * g.cell || h.z - R > g.z0 + g.H * g.cell) continue;
        for (int j = std::max(0, (int)((h.z - R - g.z0) / g.cell)); j <= std::min(g.H - 1, (int)((h.z + R - g.z0) / g.cell) + 1); ++j)
            for (int i = std::max(0, (int)((h.x - R - g.x0) / g.cell)); i <= std::min(g.W - 1, (int)((h.x + R - g.x0) / g.cell) + 1); ++i) {
                const float ex = g.x0 + i * g.cell - h.x, ez = g.z0 + j * g.cell - h.z, mx = h.c * ex - h.s * ez, mz = h.s * ex + h.c * ez;
                if (mx > h.x0 - room && mx < h.x1 + room && mz > h.z0 - room && mz < h.z1 + room) g.f[(size_t)j * g.W + i] |= 1;
            }
    }
    // other lines: crossed square on, never ridden along; a bridge or two ways meeting are closed
    g.dir.assign(g.h.size(), 0);
    for (auto& l : ob.lines) {
        const PathSeg& r = l.first; const float dx = r.u2 - r.u1, dz = r.v2 - r.v1, L = hypotf(dx, dz);
        if (L < 0.1f || std::max(r.u1, r.u2) < g.x0 - 20 || std::min(r.u1, r.u2) > g.x0 + g.W * g.cell + 20
            || std::max(r.v1, r.v2) < g.z0 - 20 || std::min(r.v1, r.v2) > g.z0 + g.H * g.cell + 20) continue;
        float a = atan2f(dz, dx); if (a < 0) a += kPi; if (a >= kPi) a -= kPi;
        const unsigned char code = (unsigned char)(1 + std::min(179, (int)(a * 180 / kPi)));
        const int n = std::max(1, (int)(L / 4));
        for (int k = 0; k <= n; ++k) {
            const float x = r.u1 + dx * k / n, z = r.v1 + dz * k / n;
            const bool bridge = l.second == 2 && eng::TerrainHeight(x, z) < kInfWater;
            const int ci = (int)lroundf((x - g.x0) / g.cell), cj = (int)lroundf((z - g.z0) / g.cell);
            for (int j = cj - 1; j <= cj + 1; ++j) for (int i = ci - 1; i <= ci + 1; ++i) {
                if (i < 0 || j < 0 || i >= g.W || j >= g.H) continue;
                const size_t c = (size_t)j * g.W + i;
                g.f[c] |= bridge ? 1 : l.second;
                if (!g.dir[c]) g.dir[c] = code;
                else if (g.dir[c] != 255) { const int d = abs((int)g.dir[c] - (int)code); if (std::min(d, 180 - d) > 30) g.dir[c] = 255; }
            }
        }
    }
    for (auto& q : ob.poles) { const int i = (int)lroundf((q.x - g.x0) / g.cell), j = (int)lroundf((q.z - g.z0) / g.cell); if (i >= 0 && j >= 0 && i < g.W && j < g.H) g.f[(size_t)j * g.W + i] |= 1; }
    // within 40 m of the user's points the lines do not count: there the route is meant to start, end or join
    for (auto& p : P) { const int ci = (int)lroundf((p.x - g.x0) / g.cell), cj = (int)lroundf((p.z - g.z0) / g.cell), rr = (int)(40 / g.cell) + 1;
        for (int j = std::max(0, cj - rr); j <= std::min(g.H - 1, cj + rr); ++j) for (int i = std::max(0, ci - rr); i <= std::min(g.W - 1, ci + rr); ++i)
            if (hypotf(g.x0 + i * g.cell - p.x, g.z0 + j * g.cell - p.z) < 40) { g.dir[(size_t)j * g.W + i] = 0; g.f[(size_t)j * g.W + i] &= 1; } }
    // a track cannot cross a road in its bend: the game refuses the rail pieces there, leaving a gap (2026-12-12). Road
    // points where the road turns over 20 deg within 30 m are closed to the rail (12 m round them)
    if (rail) for (size_t k = 0; k < roads.size(); ++k) {
        const PathSeg& a = roads[k]; const float ax = a.u2 - a.u1, az = a.v2 - a.v1; float run = 0;
        for (size_t m = k + 1; m < roads.size() && run < 30; ++m) {
            const PathSeg& b = roads[m]; if (fabsf(b.u1 - roads[m - 1].u2) > 0.5f || fabsf(b.v1 - roads[m - 1].v2) > 0.5f) break;
            const float bx = b.u2 - b.u1, bz = b.v2 - b.v1; run += hypotf(bx, bz);
            if (fabsf(atan2f(ax * bz - az * bx, ax * bx + az * bz)) < 0.35f) continue;
            bool mine = false; for (auto& p : P) mine = mine || hypotf(a.u2 - p.x, a.v2 - p.z) < 40;   // (not at the user's own points: the search could not even start there)
            if (!mine) mark(a.u2, a.v2, 1, 1); break;
        }
    }
}
// The search runs on its own thread (user 2026-12-13: "faster, and without the game freezing"): the ground and what
// stands on it are taken from the game once, route_core works on that copy, InfPicking picks the result up.
struct InfSearch {
    std::vector<rc::Stop> nodes; rc::Opt o; std::vector<PathSeg> roads; InfObstacles ob; rc::Grid map; rc::Result res;
    std::atomic<bool> stop{ false }, done{ false }; bool found = false, railNet = false, joinStart = false, joinEnd = false;
    float D = 0; DWORD t0 = 0; size_t key = 0; bool wait = false;
};
static std::shared_ptr<InfSearch> g_infSearch;
static void InfCancel() { if (g_infSearch) g_infSearch->stop = true; g_infSearch.reset(); }
static size_t InfKey() {        // the points and choices a search was made for: changed since - its result is dropped
    size_t h = g_infPts.size(); auto mix = [&](float v) { h = h * 1000003u + (size_t)(long long)(v * 10); };
    for (auto& p : g_infPts) { mix(p.x); mix(p.z); }
    for (float v : { (float)g_infNet, (float)g_infMode, (float)g_infParallel, InfPD(), (float)g_infTunnelOn, (float)g_infBridgeOn, (float)g_infJoin, (float)g_infStations,
                     (float)g_infStationType, g_infShortGrade, g_infShortRailGrade, g_infShortCut, (float)g_infUnifiedBed, (float)g_infMidRail, g_infRailMinR }) mix(v);
    return h;
}
static void InfSearchRun(std::shared_ptr<InfSearch> s) {
    try {
        s->found = rc::Route(s->nodes, s->o, [&](rc::Grid& g, const std::vector<rc::Pose>& pts) { InfGrid(g, pts, s->roads, s->ob, s->railNet, s->map); },
                             [&](float x, float z) { return s->map.at(x, z); }, s->res);
    } catch (...) { s->found = false; }     // (out of memory on a huge leg)
    s->done = true;
}
static void InfRouteDone(InfSearch& s);
// with interchanges at the crossings the route is reshaped round them first, at the build
static std::vector<V3> g_infJoints;      // crossings made junctions (their ends must snap onto the node there)
static bool InfLateSplit();
static void InfMakeRoute(bool wait = false) {
    InfCancel();
    g_infRoute.clear(); g_infRoute2.clear(); g_infMid.clear(); g_infLen = 0; g_infMaxGrade = 0; g_infRaised = 0; g_infBridges = 0; g_infTunnels = 0; g_infCuts = 0;
    if (g_infPts.size() < 2) return;
    const InfModeDef& M = kInfModes[g_infMode];
    const bool shortest = g_infMode == 4;
    const float gradeLim = shortest ? (g_infNet == 1 ? g_infShortRailGrade : g_infShortGrade) / 100 : g_infNet == 1 ? std::min(M.maxGrade * 0.35f, 0.035f) : M.maxGrade;   // a railway's grade is gentler
    std::vector<PathSeg> roads;
    {   std::vector<std::vector<V3>> L; eng::ListNetLines(0xf7a0, L);
        for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) roads.push_back({ l[k].x, l[k].z, l[k + 1].x, l[k + 1].z }); }
    const bool railNet = g_infNet == 1;
    // junctions: the route's ends moved onto a line of the same network within 40 m
    std::vector<V3> U = g_infPts;
    bool joinStart = false, joinEnd = false; V3 joinStartA{}, joinEndA{}; float joinStartDir = 0, joinEndDir = 0;   // the route's heading at the switch approach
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
            if (railNet && g_infParallel && U.size() >= 2) {
                // joined to a PAIR of tracks: the main line takes the end that has the other track of the pair on its left, D aside, so that the parallel line (D to the left)
                // meets it - the nearest end was the pair's inner one and the parallel line stood loose beside it, a dead end (in game 2026-12-15)
                const V3 o = end ? U[U.size() - 2] : U[1]; const float sg = (o.x - bq.x) * bt.x + (o.z - bq.z) * bt.z >= 0 ? 1.0f : -1.0f, tx = bt.x * sg, tz = bt.z * sg, D0 = InfPD();
                auto leftPartner = [&](const V3& q) { for (auto& l : NL) for (const V3* r : { &l.front(), &l.back() }) { const float dx = r->x - q.x, dz = r->z - q.z, d = hypotf(dx, dz); if (fabsf(d - D0) < 2.0f && dx * -tz + dz * tx > 0.8f * d) return true; } return false; };
                if (!leftPartner(bq)) { bool moved = false; for (auto& l : NL) for (const V3* r : { &l.front(), &l.back() }) if (!moved && hypotf(r->x - bq.x, r->z - bq.z) > 1.0f && hypotf(r->x - bq.x, r->z - bq.z) < D0 + 2.0f && leftPartner(*r)) { bq = { r->x, 0, r->z }; moved = true; Log("infrastructure: joined to the pair's other end %.0f %.0f (its second track is D aside to the left)", bq.x, bq.z); } }
            }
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
                {   // the switch leaves along the track and bends to a: the route's heading there is that arc's end
                    float cx = a.x - bq.x, cz = a.z - bq.z; const float cl = std::max(1.0f, hypotf(cx, cz)); cx /= cl; cz /= cl;
                    const float tx = bt.x * sgn, tz = bt.z * sgn, d = tx * cx + tz * cz, ex = 2 * d * cx - tx, ez = 2 * d * cz - tz;
                    // (the game draws the switch piece STRAIGHT from the standing end to a - in game 2026-12-15 'bulge 0.00', built start = end = chord heading, while the plan assumed a bend
                    // off the track's tangent: the next arc started 10 deg off its plan and the parallel line's offset arc met the main line; the plan is the straight piece now)
                    (void)ex; (void)ez;
                    if (end) joinEndDir = atan2f(-cz, -cx); else joinStartDir = atan2f(cz, cx);
                }
            } else (end ? joinEnd : joinStart) = true;         // road: the end piece itself is the joining piece
        }
    }
    // the stops of the route (route_core.h): routed to, a straight piece, or through a station; dir: the heading there
    // when it is given (NAN: free), level: the height there (stations)
    std::vector<rc::Stop> nodes;
    auto add = [&](const V3& p, int kind, float dir, float level) { nodes.push_back({ p.x, p.z, dir, level, kind }); };
    add(U[0], 0, NAN, NAN);
    if (joinStart && railNet) add(joinStartA, 1, joinStartDir, NAN);
    const float D = InfPD();
    InfPickStation(); g_infStationsSkipped = 0;
    // a station is a level pad with the track straight 80 m on each side: on a slope its ends stood 20-35 m off the ground and
    // the route to the next point found nothing (in game 2026-12-13, 8 stations on a hill zigzag) - there the point stays a waypoint
    auto flatEnough = [](const InfStation& st) {
        const float ux = st.e2.x - st.e1.x, uz = st.e2.z - st.e1.z, ul = std::max(1.0f, hypotf(ux, uz)), dx = ux / ul, dz = uz / ul;
        const float level = std::max(eng::TerrainHeight(st.origin.x, st.origin.z), kInfWater + 0.3f);
        for (const V3& p : { V3{ st.e1.x - dx * 80, 0, st.e1.z - dz * 80 }, st.e1, st.e2, V3{ st.e2.x + dx * 80, 0, st.e2.z + dz * 80 } })
            if (fabsf(eng::TerrainHeight(p.x, p.z) - level) > 7.0f) return false;
        return true;
    };
    for (size_t i = 1; i < U.size(); ++i) {
        InfStation st;
        const bool wantStation = railNet && g_infStations && g_infStationType >= 0 && i + 1 < U.size();
        if (wantStation && InfPlaceStation(g_infStationType, U[i], atan2f(U[i + 1].z - U[i - 1].z, U[i + 1].x - U[i - 1].x), st, g_infParallel) && !(!flatEnough(st) && ++g_infStationsSkipped)) {
            float dx = st.e2.x - st.e1.x, dz = st.e2.z - st.e1.z, dl = std::max(1.0f, hypotf(dx, dz)); dx /= dl; dz /= dl;
            const float th = atan2f(dz, dx), lead = 80, level = std::max(eng::TerrainHeight(st.origin.x, st.origin.z), kInfWater + 0.3f);
            st.two = st.two && g_infParallel;
            V3 a1{ st.e1.x - dx * lead, 0, st.e1.z - dz * lead }, a2{ st.e2.x + dx * lead, 0, st.e2.z + dz * lead };
            st.a1 = a1; st.a2 = a2;
            add(a1, 0, th, level); add(st.e1, 1, th, level); add(st.e2, 2, th, level); add(a2, 1, th, level);
            g_infStationList.push_back(st);
        } else if (i + 1 == U.size() && joinEnd && railNet) { add(joinEndA, 0, joinEndDir, NAN); add(U[i], 1, NAN, NAN); }
        else add(U[i], 0, NAN, NAN);        // a waypoint: the route turns there as suits where it goes on
    }
    // the route itself: route_core.h - straights and arcs with the road's own height, serpentines up slopes (2026-12-12)
    auto job = std::make_shared<InfSearch>();
    rc::Opt& o = job->o; rc::dbg = Log;
    o.gMax = gradeLim; o.waterY = kInfWater + 0.5f; o.portal = kInfPortal;   // (bridge ends on firm ground: the game refused one 'ending on water')
    // a railway: its own radius (trains are longer than lorries); the inner line of a pair turns D tighter and must keep it too
    o.rMin = railNet ? g_infRailMinR + (g_infParallel ? D : 0.0f) : std::max(M.rMin, g_infParallel ? D + 35.0f : 0.0f);
    if (railNet) o.rMinFloor = std::min(o.rMin, 60.0f + (g_infParallel ? D : 0.0f));   // (eased towards the old 60 m only when no way is found)
    o.side = g_infParallel ? D : 0.0f;
    o.sep = (railNet ? 24.0f : 28.0f) + (g_infParallel ? D : 0.0f) + 4;
    o.bridges = g_infBridgeOn; o.tunnels = g_infTunnelOn; o.deepTunnels = railNet;
    o.arcMaxLen = InfArcMaxLen(); o.arcMaxTurn = InfArcMaxTurn(); o.tEnd = -kInfPortal;
    o.wCut = std::clamp(M.slopeW / 40, 0.3f, 2.5f); o.waterW = M.waterW; o.tunnelW = M.tunnelW; o.noise = M.noise * 0.8f; o.seed = g_infSeed;
    o.maxCut = o.maxFill = M.maxCut; o.cellK = 18;
    if (shortest) { o.maxCut = o.maxFill = g_infShortCut; o.wCut = 0.05f; o.wSlope = 2; o.wDk = 15; o.wCurv = 0.2f; o.greed = 1.3f; }   // earthworks almost free: length decides
    o.fillCap = shortest ? g_infShortCut : 10.0f; o.maxFill = o.fillCap;   // (banks up to the cap, bridges only beyond it: a long bridge over almost flat land where a low bank would do, user 2026-12-13)
    o.tDepth = std::max(8.0f, o.maxCut); o.stop = &job->stop;
    job->nodes = nodes; job->roads = roads; job->ob = InfReadObstacles();
    for (size_t i = 0; i < U.size(); ++i) {
        const V3& p = U[i]; const char* why = nullptr;
        const float room = (railNet ? 3.0f : 5.0f) + 4;
        if (fabsf(p.x) > 7990 || fabsf(p.z) > 7990) why = "за краем карты, там игра не строит";
        else if (!g_infBridgeOn && eng::TerrainHeight(p.x, p.z) < kInfWater) why = "в воде, а мосты выключены";
        else for (auto& h : job->ob.houses) { const float ex = p.x - h.x, ez = p.z - h.z, mx = h.c * ex - h.s * ez, mz = h.s * ex + h.c * ez;
            if (mx > h.x0 - room && mx < h.x1 + room && mz > h.z0 - room && mz < h.z1 + room) { why = "стоит на здании или вплотную к нему"; break; } }
        Log("infrastructure: point %d at %.0f %.0f h %.0f%s", (int)i + 1, p.x, p.z, eng::TerrainHeight(p.x, p.z), why ? " - unusable" : "");
        if (why) { char t[200]; snprintf(t, sizeof(t), T("Точка %d %s. Переставьте её."), (int)i + 1, T(why)); g_infNote = t; return; }
    } job->railNet = railNet; job->joinStart = joinStart; job->joinEnd = joinEnd;
    job->D = D; job->t0 = GetTickCount(); job->key = InfKey();
    {   rc::Grid& m = job->map; float lx = 1e9f, lz = 1e9f, hx = -1e9f, hz = -1e9f;     // the ground round all the legs
        for (auto& p : nodes) { lx = std::min(lx, p.x); lz = std::min(lz, p.z); hx = std::max(hx, p.x); hz = std::max(hz, p.z); }
        const float margin = std::max(700.0f, 0.6f * hypotf(hx - lx, hz - lz)) + 100;
        m.x0 = lx - margin; m.z0 = lz - margin; const float wx = hx + margin - m.x0, wz = hz + margin - m.z0;
        m.cell = std::max(10.0f, sqrtf(wx * wz / 2500000.0f)); m.W = (int)(wx / m.cell) + 2; m.H = (int)(wz / m.cell) + 2;
        m.h.resize((size_t)m.W * m.H);
        for (int j = 0; j < m.H; ++j) for (int i = 0; i < m.W; ++i) m.h[(size_t)j * m.W + i] = eng::TerrainHeight(m.x0 + i * m.cell, m.z0 + j * m.cell);
    }
    job->wait = wait;
    Log("infrastructure: ground taken in %lu ms, searching", GetTickCount() - job->t0);
    g_infNote.clear(); g_infSearch = job;
    if (wait) { InfSearchRun(job); g_infSearch.reset(); InfRouteDone(*job); }
    else std::thread(InfSearchRun, job).detach();
}
static void InfRouteTick() {
    if (!g_infSearch || !g_infSearch->done) return;
    auto s = g_infSearch; g_infSearch.reset();
    if (s->key == InfKey() && eng::Ready()) InfRouteDone(*s); else g_infForceD = 0;
}
static void InfSplitCrossings(std::vector<InfPiece>& r1, std::vector<InfPiece>& r2);
static void InfRouteDone(InfSearch& s) {
    const bool forcedRun = g_infForceD > 0; struct ForceReset { bool on; ~ForceReset() { if (on) g_infForceD = 0; } } forceReset{ forcedRun };
    rc::Result& res = s.res; rc::Opt o = s.o; o.stop = nullptr;
    float D = s.D; const bool railNet = s.railNet, joinStart = s.joinStart, joinEnd = s.joinEnd; const std::vector<rc::Stop>& nodes = s.nodes;
    const DWORD t0 = s.t0;
    if (!s.found) {
        g_infNote = T("Путь не найден: склон слишком крутой, вода, здания или дороги вокруг. Включите мосты и тоннели или добавьте промежуточную точку.");
        const int k = res.failed;
        if (k > 0 && k < (int)nodes.size()) { char t[200]; snprintf(t, sizeof(t), T("Не получается участок от (%.0f, %.0f) до (%.0f, %.0f)."), nodes[k - 1].x, nodes[k - 1].z, nodes[k].x, nodes[k].z); g_infNote += "\n"; g_infNote += t; }
        Log("infrastructure: no way, %lu ms, stop %d of %d", GetTickCount() - t0, k, (int)nodes.size()); return; }
    std::vector<rc::Piece>& P = res.pieces; std::vector<char>& skip = res.skip; const int expanded = res.expanded;
    std::string eased = res.eased >= 4 || res.eased == 2 ? T("Склон крутой: выемки и насыпи глубже обычных.") : "";
    if (res.direct) { if (!eased.empty()) eased += "\n"; char t[200]; snprintf(t, sizeof(t), T("Участков по прямой: %d - там мосты и тоннели вместо обхода."), res.direct); eased += t; }
    if (res.gMax > o.gMax * 1.01f) { if (!eased.empty()) eased += "\n"; eased += T("Склон слишком крутой: уклон увеличен."); }
    if (railNet && res.rUsed < o.rMin * 0.99f && res.rUsed < 1e8f) { if (!eased.empty()) eased += "\n"; char t[160]; snprintf(t, sizeof(t), T("Радиус поворота уменьшен до %.0f м: с заданным путь не находится."), res.rUsed - (g_infParallel ? D : 0.0f)); eased += t; }
    if (g_infStationsSkipped) { if (!eased.empty()) eased += "\n"; char t[160]; snprintf(t, sizeof(t), T("Станций не поставлено: %d - там склон, нужна ровная площадка."), g_infStationsSkipped); eased += t; }
    if (P.empty()) return;
    o.gMax = res.gMax; o.maxCut = res.cut; o.maxFill = o.fillCap;     // the limits the search used
    // the inner line of a railway pair runs on a shorter arc, so the same rise is steeper there (rMin / (rMin - D) times): the game
    // refused such pieces as "too steep of a descent" (message 1106) at 15 %; the profile keeps the INNER line under the limit
    if (railNet && g_infParallel && o.rMin > D + 20) o.gMax = std::min(res.gMax, std::max(0.02f, res.gMax * (o.rMin - D) / o.rMin * 1.04f));
    auto heights = [&](std::vector<rc::Piece>& L, float side, float under) {     // under: a line sharing the tunnel mouths
        std::vector<float> gy(L.size() + 1);
        for (size_t i = 0; i < gy.size(); ++i) { float x, z; rc::Joint(L, i, side, x, z); gy[i] = eng::TerrainHeight(x, z);
            if (under != 0 && ((i < L.size() && L[i].tunnel) || (i > 0 && L[i - 1].tunnel))) { rc::Joint(L, i, under, x, z); gy[i] = std::min(gy[i], eng::TerrainHeight(x, z)); } }
        rc::Profile(o, L, gy);
        return gy;
    };
    {   std::vector<float> gy = heights(P, 0, g_infParallel && g_infUnifiedBed ? (railNet ? std::max(D, 18.0f) : D) : 0.0f);
        // the second line lies up to 18 m aside (railway with bridges or tunnels): its ground decides how deep a tunnel mouth is
        // and how high a bank - a mouth planned 4 m under the main line's ground stood nearly at the other line's (4 of 14
        // tunnels refused, in game 2026-12-13)
        if (g_infParallel) { const float sd = railNet ? std::max(D, 18.0f) : D;
            for (size_t i = 0; i < gy.size(); ++i) { float x, z; rc::Joint(P, i, sd, x, z); gy[i] = std::min(gy[i], eng::TerrainHeight(x, z)); } }
        const float sdT = g_infParallel ? (railNet ? std::max(D, 18.0f) : D) : 0.0f;
        // (the game wants cover over the width of the bore too, about 6 m to either side: tunnels refused where one side was 1 m or less)
        rc::Tunnels(o, P, gy, &skip, [sdT](float x, float z, float th) { float g = 1e9f;
            for (float off : { 0.0f, sdT }) if (off == 0 || sdT != 0) for (float lat : { -6.0f, 0.0f, 6.0f }) g = std::min(g, eng::TerrainHeight(x - sinf(th) * (off + lat), z + cosf(th) * (off + lat)));
            return g; });       // a mountain is not dug away
        rc::Viaducts(o, P, gy, &skip);      // and a valley is not filled up
        const int thin = rc::OpenThinTunnels(P, &skip, [sdT](float x, float z, float th) { float g = 1e9f;
            for (float off : { 0.0f, sdT }) if (off == 0 || sdT != 0) for (float lat : { -6.0f, 0.0f, 6.0f }) g = std::min(g, eng::TerrainHeight(x - sinf(th) * (off + lat), z + cosf(th) * (off + lat)));
            return g; }, 2.0f);
        const int deeper = rc::DeepenMouths(o, P, [sdT](float x, float z, float th) { float g = 1e9f;
            for (float off : { 0.0f, sdT }) if (off == 0 || sdT != 0) for (float lat : { -6.0f, 0.0f, 6.0f }) g = std::min(g, eng::TerrainHeight(x - sinf(th) * (off + lat), z + cosf(th) * (off + lat)));
            return g; });
        if (deeper) Log("infrastructure: %d tunnel mouths lowered: the ground over their low side was under 3.6 m", deeper);
        if (thin) Log("infrastructure: %d tunnels with too thin a cover to one side became open cuttings", thin); }
    // two railway bridges or tunnels side by side need room: 6 m apart one was refused, 12 m all six bridges built (in
    // game 2026-12-13). Roads: a wider gap did not help - their second bridge is often refused (not solved)
    bool wider = false;
    if (g_infParallel) {
        bool br = false, tn = false; for (auto& q : P) { br = br || q.bridge; tn = tn || q.tunnel; }
        const float need = railNet && (br || tn) ? 18.0f : 0.0f;   // (18: all 5 bridges of the ten-point railway built, with 12 three were refused, in game 2026-12-13)
        if (D < need) {
            // (the search itself must know the second line's place - houses, water and ground 18 m aside; widened afterwards, its
            // bridges and tunnels were refused far more often: 21..31 pieces against 5 in game 2026-12-13): once more with it
            if (!forcedRun) { g_infForceD = need; Log("infrastructure: bridges or tunnels on the railway - the search is run again with the lines %.0f m apart", need);
                g_infRoute.clear(); g_infRoute2.clear(); InfMakeRoute(s.wait); return; }
            D = need; wider = true; }
    }
    for (size_t i = 0; i < P.size(); ++i) if (P[i].tunnel) {       // how the mouths stand: the box shows only where it is above the ground (in game 2026-12-14)
        auto dep = [&](float x, float z, float y) { return eng::TerrainHeight(x, z) - y; };
        const rc::Piece& t = P[i]; float cutBefore = 0, cutAfter = 0; int nb = 0, na = 0;
        for (size_t q = i; q-- > 0 && nb < 4 && !P[q].tunnel; ++nb) cutBefore = std::max(cutBefore, dep(P[q].ax, P[q].az, P[q].ay));
        for (size_t q = i + 1; q < P.size() && na < 4 && !P[q].tunnel; ++q, ++na) cutAfter = std::max(cutAfter, dep(P[q].bx, P[q].bz, P[q].by));
        Log("tunnel %d: %.0f m long, mouth A %.0f %.0f %.1f m under the ground, mouth B %.0f %.0f %.1f m under the ground, deepest cut in the 4 pieces before it %.1f m, after it %.1f m", (int)i,
            hypotf(t.bx - t.ax, t.bz - t.az), t.ax, t.az, dep(t.ax, t.az, t.ay), t.bx, t.bz, dep(t.bx, t.bz, t.by), cutBefore, cutAfter); }
    auto toPiece = [&](const rc::Piece& q) {
        V3 a{ q.ax, eng::TerrainHeight(q.ax, q.az), q.az }, b{ q.bx, eng::TerrainHeight(q.bx, q.bz), q.bz };
        InfPiece pc{ a, b, q.ay - a.y, q.by - b.y, q.bridge, q.tunnel };
        pc.curve = q.curve; pc.th0 = q.ath; pc.th1 = q.bth; pc.va = a; pc.vb = b;
        if (pc.bridge) pc.ha = pc.hb = 0;
        return pc;
    };
    size_t firstReal = 0, lastReal = P.size() - 1;
    for (size_t i = 0; i < P.size(); ++i) {
        const float len = hypotf(P[i].bx - P[i].ax, P[i].bz - P[i].az);
        g_infLen += len;
        if (skip[i]) continue;                          // through a station: its own track
        InfPiece pc = toPiece(P[i]);
        if (joinStart && railNet && i == firstReal) pc.join = 1;
        if (joinEnd && railNet && i == lastReal) pc.join = 2;
        if (joinStart && !railNet && i == firstReal) pc.join = 1;
        if (joinEnd && !railNet && i == lastReal) pc.join = 2;
        g_infRoute.push_back(pc);
        if (pc.bridge) ++g_infBridges; else if (pc.tunnel) ++g_infTunnels;
        else {
            g_infMaxGrade = std::max(g_infMaxGrade, fabsf(P[i].by - P[i].ay) / std::max(1.0f, len));
            if (pc.ha > 1 || pc.hb > 1) ++g_infRaised;
            if (pc.ha < -1 || pc.hb < -1) ++g_infCuts;
        }
    }
    if (res.direct) {       // led straight: never at the price of a giant bank (user 2026-12-13)
        float bank = 0, bx = 0, bz = 0;
        for (auto& p : g_infRoute) if (!p.bridge && !p.tunnel) for (int q = 0; q <= 4; ++q) {
            const float x = p.a.x + (p.b.x - p.a.x) * q / 4, z = p.a.z + (p.b.z - p.a.z) * q / 4;
            const float f = p.a.y + p.ha + (p.b.y + p.hb - p.a.y - p.ha) * q / 4 - eng::TerrainHeight(x, z);
            if (f > bank) { bank = f; bx = x; bz = z; } }
        if (bank > o.fillCap + 5) {
            char t[240]; snprintf(t, sizeof(t), T("Здесь перепад слишком большой для этого уклона: вышла бы насыпь %.0f м у (%.0f, %.0f). Добавьте точки, чтобы путь был длиннее, или увеличьте уклон."), bank, bx, bz);
            g_infRoute.clear(); g_infNote = t; Log("infrastructure: a straight leg would need a %.0f m bank at %.0f %.0f - refused", bank, bx, bz); return; }
        if (g_infMaxGrade > o.gMax * 1.5f) {       // nor steps the game would not take
            g_infRoute.clear(); g_infNote = T("Путь не найден: склон слишком крутой, вода, здания или дороги вокруг. Включите мосты и тоннели или добавьте промежуточную точку.");
            Log("infrastructure: a straight leg would need a %.0f %% step - refused", g_infMaxGrade * 100); return; }
    }
    // the parallel line: the same arcs round the same centres, D metres to the left; at stations it swings to the
    // second track (or 16 m beside a single one) over the approaches
    if (g_infParallel) {
        std::vector<rc::Piece> P2 = rc::Offset(P, D);
        std::vector<char> own(P.size(), 0);
        for (auto& st : g_infStationList) {
            const float ux = st.e2.x - st.e1.x, uz = st.e2.z - st.e1.z, ul = std::max(1.0f, hypotf(ux, uz)), nx = -uz / ul, nz = ux / ul;
            const float gap = st.two ? (st.f1.x - st.e1.x) * nx + (st.f1.z - st.e1.z) * nz : std::max(D, 16.0f);
            auto move = [&](float& x, float& z, const V3& at) { if (hypotf(x - (at.x + nx * D), z - (at.z + nz * D)) < 3) { x = at.x + nx * gap; z = at.z + nz * gap; } };
            for (size_t i = 0; i < P2.size(); ++i) {
                move(P2[i].ax, P2[i].az, st.e1); move(P2[i].bx, P2[i].bz, st.e1); move(P2[i].ax, P2[i].az, st.e2); move(P2[i].bx, P2[i].bz, st.e2);
                if (skip[i] && st.two && hypotf(P[i].ax - st.e1.x, P[i].az - st.e1.z) < 3) own[i] = 1;
            }
        }
        if (!g_infUnifiedBed) heights(P2, 0, 0); else for (size_t i = 0; i < P2.size(); ++i) { P2[i].ay = P[i].ay; P2[i].by = P[i].by; }
        int blocked = 0;
        for (size_t i = 0; i < P2.size(); ++i) {
            if (own[i]) continue;                      // the station's second track is built with it
            InfPiece pc = toPiece(P2[i]);
            for (int q = 1; q < 8; ++q) if (eng::Occupied(pc.a.x + (pc.b.x - pc.a.x) * q / 8, pc.a.z + (pc.b.z - pc.a.z) * q / 8) & 1) { ++blocked; break; }
            g_infRoute2.push_back(pc);
        }
        if (g_infMidRail && g_infNet == 0) for (auto& q : rc::Offset(P, D / 2)) if (!q.bridge && !q.tunnel) {
            InfPiece m = toPiece(q); g_infMid.push_back(m); }
        if (!railNet && (joinStart || joinEnd)) {
            std::vector<std::vector<V3>> NL2; eng::ListNetLines(0xf7a0, NL2);
            if (joinStart) InfJoinParallel(true, NL2);
            if (joinEnd) InfJoinParallel(false, NL2);
        }
        Log("infrastructure: parallel route %.0f m aside, %d pieces, %d cross a building", D, (int)g_infRoute2.size(), blocked);
    }
    g_infJoints.clear();        // pieces cut at crossings, short ones merged: now, so that the plan shows them as built
    if (g_infNet == 0 && !InfLateSplit()) InfSplitCrossings(g_infRoute, g_infRoute2);
    InfOverlaps(s.ob, nodes);
    Log("infrastructure: search %d states, %lu ms, radius %.0f m%s%s", expanded, GetTickCount() - t0, o.rMin, eased.empty() ? "" : " - eased: ", eased.c_str());
    char b[220]; snprintf(b, sizeof(b), T("Путь: %.0f м, %d кусков, наибольший уклон %.1f %%, насыпей %d, выемок %d, мостов %d, тоннелей %d, станций %d, примыканий %d"), g_infLen, (int)g_infRoute.size(), g_infMaxGrade * 100, g_infRaised, g_infCuts, g_infBridges, g_infTunnels, (int)g_infStationList.size(), g_infJoined);
    g_infNote = b;
    {   float fill = 0, cut = 0;
        for (auto& p : g_infRoute) if (!p.bridge && !p.tunnel) for (float h : { p.ha, p.hb }) { fill = std::max(fill, h); cut = std::max(cut, -h); }
        char e[160]; snprintf(e, sizeof(e), T("Земляные работы: насыпь до %.1f м, выемка до %.1f м"), fill, cut); g_infNote += "\n"; g_infNote += e; Log("infrastructure: earthworks: bank up to %.1f m, cut up to %.1f m", fill, cut);
        if (fill > o.fillCap + 5) {            // (diagnostics: the piece with the tallest bank and the ones around it)
            size_t w = 0; float wf = -1e9f; for (size_t i = 0; i < g_infRoute.size(); ++i) { const auto& p = g_infRoute[i]; if (!p.bridge && !p.tunnel) { const float f = std::max(p.ha, p.hb); if (f > wf) { wf = f; w = i; } } }
            for (size_t i = w >= 3 ? w - 3 : 0; i < std::min(g_infRoute.size(), w + 4); ++i) { const auto& p = g_infRoute[i];
                Log("  piece %d%s%s%s %.0f %.0f -> %.0f %.0f: y %.1f -> %.1f, ground %.1f -> %.1f, middle ground %.1f", (int)i, p.bridge ? " bridge" : "", p.tunnel ? " tunnel" : "", p.curve ? " arc" : "", p.a.x, p.a.z, p.b.x, p.b.z,
                    p.a.y + p.ha, p.b.y + p.hb, p.a.y, p.b.y, eng::TerrainHeight((p.a.x + p.b.x) / 2, (p.a.z + p.b.z) / 2)); } } }
    if (!eased.empty()) g_infNote += "\n" + eased;
    if (wider) { char w[200]; snprintf(w, sizeof(w), T("Мосты и тоннели двух линий ближе игра не принимает: линии раздвинуты до %.0f м."), D); g_infNote += "\n"; g_infNote += w; }
    {   int steep = 0; for (auto* L : { &g_infRoute, &g_infRoute2 }) for (auto& p : *L) if (!p.bridge && !p.tunnel) {      // (diagnostics: a piece steeper than the limit)
            const float len = std::max(1.0f, hypotf(p.b.x - p.a.x, p.b.z - p.a.z)), gr = fabsf((p.b.y + p.hb) - (p.a.y + p.ha)) / len;
            if (gr > std::max(o.gMax, 0.001f) * 1.5f && steep++ < 6) Log("infrastructure: steep piece %.0f %%: %.0f %.0f y %.1f -> %.0f %.0f y %.1f (limit %.1f %%)", gr * 100, p.a.x, p.a.z, p.a.y + p.ha, p.b.x, p.b.z, p.b.y + p.hb, o.gMax * 100); }
        if (steep) Log("infrastructure: %d pieces steeper than 1.5 x the limit", steep); }
    float lo = 1e9f, hi = -1e9f; for (auto& q : P) { lo = std::min(lo, q.ay); hi = std::max(hi, q.ay); }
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
static bool InfLateSplit() { return g_infAutoIc || (g_infOneWay && g_infOneWayKind == 0 && g_infParallel); }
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
static inline bool InfTrue(const InfPiece& p) { return p.th0 < 1e8f && hypotf(p.a.x - p.va.x, p.a.z - p.va.z) < 0.3f && hypotf(p.b.x - p.vb.x, p.b.z - p.vb.z) < 0.3f; }
static std::vector<V3> InfShape(const InfPiece& p, V3 t0) {
    if (p.curve && InfTrue(p)) t0 = { cosf(p.th0), 0, sinf(p.th0) };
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
        if (InfTrue(p)) t = { cosf(p.th1), 0, sinf(p.th1) };
        else if (p.curve && k > 0) { float d = t.x * ch.x + t.z * ch.z; t = { 2 * d * ch.x - t.x, 0, 2 * d * ch.z - t.z }; } else t = ch;   // end tangent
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
static void PieceShape(const V3& a, const V3& b, bool arc, const V3& t, int n, std::vector<V3>& out, V3& tEnd, float bendR);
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
                const float lim = InfArcMaxTurn() / 2 + 0.03f;      // (a piece up to the game's measured limit stays whole)
                if (dev > lim && dev <= 2 * lim && !p.rev && !p.bridge && !p.tunnel) {     // two arcs, not a corner (user 2026-12-13)
                    std::vector<V3> sh; V3 te; PieceShape(p.a, p.b, true, t, 8, sh, te, 0);
                    V3 M = sh[4]; M.y = eng::TerrainHeight(M.x, M.z);
                    InfPiece q = p; const float ym = (p.a.y + p.ha + p.b.y + p.hb) / 2;
                    p.b = M; p.hb = ym - M.y; q.a = M; q.ha = ym - M.y; if (p.join == 2) p.join = 0; if (q.join == 1) q.join = 0;
                    L->insert(L->begin() + k + 1, q); --k; continue;
                }
                if (dev > lim) { p.curve = false; ++loops; } }
            if (p.curve && k > 0) { float d = t.x * ch.x + t.z * ch.z; t = { 2 * d * ch.x - t.x, 0, 2 * d * ch.z - t.z }; } else t = ch;
        }
    }
    if (loops) Log("infrastructure: %d arcs turning over %.0f deg in one piece built straight (they would loop)", loops, InfArcMaxTurn() * 57.3f);
}
// Embankments (user, 2026-12-01: "the joins with the bridges are not smooth but abrupt - raise the ground smoothly and
// then lay the road; the bridge is entered at 90 deg, everywhere"): the game lays a road piece on the ground whatever
// height it is given - only bridge pieces keep theirs - so an embankment piece planned 0 -> 10 m lay flat and the bridge
// stood 10 m up at its end, a wall between. Now the ground itself is raised (lowered for a cutting) along every such
// piece, the full road width, rising evenly, before the pieces are built; every piece then carries absolute heights.
static bool g_infChordBends = false;   // railway bends as chains of straight chords (see BuildWithEmbankments)
static std::vector<eng::InstantJob> g_embJobs; static bool g_embWait = false; static DWORD g_embT = 0;
// a late retry (user's route 2026-12-04: a parallel piece refused in the build was accepted alone a while later - the
// game was still busy round the roads just built): 15 s after the queue ends its refused road pieces are queued once more
static std::vector<eng::InstantJob> g_lateQueued, g_lateJobs; static int g_lateState = 0, g_lateRound = 0; static DWORD g_lateT = 0;
// Refused route pieces are tried again after the build, up to six rounds (10 s .. 60 s apart). A stretch of the parallel
// line was refused during the build and 15 s after it; each later round built one or two more of it (5 -> 3 -> 1 in
// three rounds) and the rest built minutes later (in game 2026-12-04).
static const int kLateRounds = 6; static const DWORD kLateDelay[kLateRounds] = { 10000, 15000, 20000, 30000, 45000, 60000 };
static void QueueWithLateRetry(const std::vector<eng::InstantJob>& jobs) { eng::QueueInstant(jobs); g_lateQueued = jobs; g_lateState = 1; g_lateRound = 0; }
static void PlanRefused(const std::vector<eng::InstantJob>& refused);
static void LateRetryTick() {
    if (g_lateState == 1 && !eng::InstantBusy()) {
        std::vector<int> codes; eng::InstantResults(codes); g_lateJobs.clear();
        for (size_t i = 0; i < g_lateQueued.size() && i < codes.size(); ++i) if (g_lateQueued[i].kind == 1 && codes[i] != 1) g_lateJobs.push_back(g_lateQueued[i]);
        g_lateState = g_lateJobs.empty() || g_lateRound >= kLateRounds ? 0 : 2; g_lateT = GetTickCount();
        if (g_lateState == 2) Log("late retry %d: %d refused road pieces again in %d s", g_lateRound + 1, (int)g_lateJobs.size(), (int)(kLateDelay[g_lateRound] / 1000));
        else if (!g_lateJobs.empty()) { Log("late retry: %d road pieces still refused", (int)g_lateJobs.size()); PlanRefused(g_lateJobs); }
    } else if (g_lateState == 2 && GetTickCount() - g_lateT > kLateDelay[g_lateRound] && !eng::InstantBusy()) {
        eng::QueueInstant(g_lateJobs); Log("late retry: %d pieces queued", (int)g_lateJobs.size());
        g_lateQueued = g_lateJobs; ++g_lateRound; g_lateState = 1;
    }
}
static void PieceShape(const V3& a, const V3& b, bool arc, const V3& t, int n, std::vector<V3>& out, V3& tEnd, float bendR = 0);
// The formation under a route (user, 2026-12-07, with photos: a flat bed under the road / railway, here a bank, there
// just levelled as in reality, flat top and a bit of flat shoulder, then the ground as it is). The grade line runs
// smoothly from joint to joint; every heightmap texel (9.8 m) within the bed's half width of it is set to the grade - a
// texel more than the road, the ground is interpolated between texels - and beyond it slopes of 1 : 1.5 run into the
// natural ground (2026-12-12: nearest point alone gave saw teeth between the legs of a serpentine). Texels under
// buildings and the game's other lines stay. Route and interchange pieces keep their designed heights.
static const float kBedSlope = 1.5f;
static std::vector<eng::InstantJob> g_tunnels, g_tunRest, g_tunPlain; static bool g_tunWait = false;
struct TunUndo { size_t tun, rest; eng::InstantJob was; };      // a tunnel end brought out to the ground moved a piece of the rest too: kept to put both back when the game refuses the tunnel
static std::vector<TunUndo> g_tunUndo;
static std::vector<eng::InstantJob> g_tunSend;   // what is queued when the mouths are dug
static bool g_tunHold = false;      // the mouths are being dug; the tunnels are queued when the ground is ready
// the ground in front of every tunnel mouth and a few metres into it is levelled down to the road BEFORE the tunnel is built: only a tunnel whose mouth stands above the
// ground when it is built gets its box and portal (in game 2026-12-15 mouths dug open afterwards stayed bare)
static bool PreDigMouths(const std::vector<eng::InstantJob>& tun) {
    float ox = 0, oz = 0, step = 0; if (!eng::TerrainGrid(ox, oz, step)) return false;
    std::map<std::pair<int, int>, float> mouth;
    for (auto& t : tun) for (int e = 0; e < 2; ++e) {
        const V3 &P = e ? t.b : t.a, &Q = e ? t.a : t.b; const float y = (e ? t.hb : t.ha) - 0.2f;
        const float L = std::max(1.0f, hypotf(Q.x - P.x, Q.z - P.z)), ux = (Q.x - P.x) / L, uz = (Q.z - P.z) / L;
        for (int cx = (int)ceilf((P.x - 28 - ox) / step); cx <= (int)floorf((P.x + 28 - ox) / step); ++cx)
            for (int cz = (int)ceilf((P.z - 28 - oz) / step); cz <= (int)floorf((P.z + 28 - oz) / step); ++cz) {
                const float x = ox + cx * step, z = oz + cz * step, along = (x - P.x) * ux + (z - P.z) * uz;
                if (along < -20 || along > 14 || fabsf((x - P.x) * uz - (z - P.z) * ux) > 13) continue;
                if (eng::TerrainHeight(x, z) > y && !(eng::Occupied(x, z) & 1)) { auto f = mouth.emplace(std::make_pair(cx, cz), y).first; f->second = std::min(f->second, y); } }
    }
    if (mouth.empty()) return false;
    std::vector<V3> lv; for (auto& m : mouth) lv.push_back({ ox + m.first.first * step, m.second, oz + m.first.second * step });
    std::map<int, std::vector<int>> rows; for (auto& m : mouth) rows[m.first.second].push_back(m.first.first);
    std::vector<std::pair<V3, V3>> boxes;
    for (auto& r : rows) { std::vector<int>& v = r.second; std::sort(v.begin(), v.end()); const float z = oz + r.first * step;
        for (size_t i = 0, j = 0; i < v.size(); i = j + 1) { for (j = i; j + 1 < v.size() && v[j + 1] <= v[j] + 1 && v[j + 1] - v[i] < 6; ++j) {}
            boxes.push_back({ { ox + v[i] * step - step / 2, 0, z - step / 2 }, { ox + v[j] * step + step / 2, 0, z + step / 2 } }); } }
    if (!boxes.empty()) eng::RequestTreeDelete(boxes);
    eng::QueueLevel(lv, true); Log("embankments: %d texels in front of the tunnel mouths dug before the tunnels are built", (int)lv.size());
    return true;
}   // tunnels built first, the rest after
// A refused tunnel is asked again (in game 2026-12-13: 2 of 8 tunnels of a ten-point railway were refused once, never asked
// again, and the track ended at the hill with nothing behind it): twice more, 6 s apart (the second time 1.5 m deeper): it is the
// same refusal every time when the ground cover is too thin to one side (in game 6 tries at 0, -1.5, +1, -3, +2 m all refused);
// then an open cutting takes its place
static std::vector<int> g_tunAsked; static int g_tunTry = 0; static DWORD g_tunSent = 0; static float g_tunDelta = 0;
static std::vector<V3> g_bedExtra;   // platforms the next bed levels too (x, height, z)
struct BedSample { float x, z, dx, dz, y; }; static std::vector<BedSample> g_bedSamples;   // the grade at piece middles (test DistrictPlanner.bedcheck)
static void BuildBed(std::vector<eng::InstantJob>& jobs) {
    float ox = 0, oz = 0, step = 0;
    if (!eng::TerrainGrid(ox, oz, step)) { Log("bed: no terrain grid"); return; }
    std::vector<V3> other;      // roads, paths and rails already standing: their ground stays
    for (int mo : { 0xf7a0, 0xf968, 0xf908 }) {
        std::vector<std::vector<V3>> L; eng::ListNetLines(mo, L);
        for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) {
            const int n = std::max(1, (int)(hypotf(l[k + 1].x - l[k].x, l[k + 1].z - l[k].z) / 4));
            for (int q = 0; q <= n; ++q) { const float x = l[k].x + (l[k + 1].x - l[k].x) * q / n, z = l[k].z + (l[k + 1].z - l[k].z) * q / n, y = l[k].y + (l[k + 1].y - l[k].y) * q / n;
                if (eng::TerrainHeight(x, z) - y > 10.0f) continue;      // (a tunnel deep under the hill is no line on its ground: another stretch of the route crossing over it got no bed there, in game 2026-12-15)
                other.push_back({ x, 0, z }); }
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
    // a tunnel's mouth stands at the height the tunnel was built at: the pieces' own heights are over the ground as it was BEFORE the cuttings in front of the mouths were dug,
    // so ground + h put the joint up to 12 m too deep and the last piece before the mouth was refused (1185 / 1106, road pair in game 2026-12-15)
    for (auto& t : g_tunnels) for (const V3* q : { &t.a, &t.b }) {
        auto f = at.find({ (int)lroundf(q->x), (int)lroundf(q->z) }); if (f == at.end()) continue;
        N[f->second].y = q == &t.a ? t.ha : t.hb; N[f->second].fixed = true; }
    for (int it = 0; it < 12; ++it) for (auto& n : N) {       // smooth grade: a joint eases toward its neighbours, at most 5 m off the ground
        if (n.fixed || n.to.size() != 2) continue;
        const Node &p = N[n.to[0]], &q = N[n.to[1]];
        const float dp = std::max(1.0f, hypotf(p.x - n.x, p.z - n.z)), dq = std::max(1.0f, hypotf(q.x - n.x, q.z - n.z));
        n.y = std::clamp(0.5f * n.y + 0.5f * (p.y * dq + q.y * dp) / (dp + dq), n.g - 5.0f, n.g + 5.0f);
    }
    std::vector<float> yPlan(N.size()); for (size_t i = 0; i < N.size(); ++i) yPlan[i] = N[i].y;
    // the track out of a tunnel climbs 3.5 % at most (the parallel line's first piece rose 5.7 % from its portal: refused)
    for (auto& t : g_tunnels) for (const V3* q : { &t.a, &t.b }) {
        auto f = at.find({ (int)lroundf(q->x), (int)lroundf(q->z) }); if (f == at.end()) continue;
        Log("bed: tunnel end %.0f %.0f job y %.1f, joint plan %.1f smoothed %.1f ground %.1f", q->x, q->z, q==&t.a ? t.ha : t.hb, yPlan[f->second], N[f->second].y, N[f->second].g);
        // (only the first two pieces: the clamp went on for eight, and the rise the plan had made over them came back as a step of
        // 14 m between the eighth and the ninth joint - in game 2026-12-13 with a plan grade over 3.5 %; after them the grade may
        // be the plan's own, 15 % at most, which carries the shift on without a step)
        for (int prev = -1, k = f->second, steps = 0; steps < 60; ++steps) {
            int nx = -1; for (int o : N[k].to) if (o != prev) nx = o;
            if (nx < 0) break;
            const float m = (steps < 2 ? 0.035f : 0.11f) * hypotf(N[nx].x - N[k].x, N[nx].z - N[k].z);
            N[nx].y = std::clamp(N[nx].y, N[k].y - m, N[k].y + m);
            prev = k; k = nx;
        }
    }
    {   int moved = 0; for (size_t i = 0; i < N.size(); ++i) if (fabsf(N[i].y - yPlan[i]) > 0.5f && moved++ < 30)
            Log("bed: joint %.0f %.0f moved %.1f m by the grade smoothing / tunnel-exit clamp (plan %.1f -> %.1f, ground %.1f)", N[i].x, N[i].z, N[i].y - yPlan[i], yPlan[i], N[i].y, N[i].g); }
    // texel targets: the grade of the nearest point inside its bed; beyond it, the natural ground held within the slopes
    // of every point of the grade line near
    struct Cell { float d, y, flat, lo, hi; };
    std::map<std::pair<int, int>, Cell> cells; std::map<std::pair<int, int>, float> under;   // under: the highest the ground may be there - no road or deck is poked through
    V3 tPrev{ 0, 0, 0 }, endPrev{ 1e9f, 0, 1e9f }; int beds = 0;
    g_bedSamples.clear();
    for (size_t i = 0; i < jobs.size(); ++i) {
        auto& j = jobs[i]; if (j.kind != 1) continue;
        const float L = hypotf(j.b.x - j.a.x, j.b.z - j.a.z);
        std::vector<V3> shape; V3 tEnd;
        const bool hasSd = j.curve && (j.sdx != 0 || j.sdz != 0);      // (the plan's true start heading, else the heading carried from the piece before)
        PieceShape(j.a, j.b, j.curve && (hasSd || hypotf(j.a.x - endPrev.x, j.a.z - endPrev.z) < 0.5f), hasSd ? V3{ j.sdx, 0, j.sdz } : tPrev, std::max(2, (int)(L / 3)), shape, tEnd, 0);
        tPrev = tEnd; endPrev = j.b;
        if (L < 1) continue;
        const float ya = N[ends[i].first].y, yb = N[ends[i].second].y; const int n = (int)shape.size() - 1;
        const bool bridge = j.lineType == 10;
        if (!bridge && n >= 2) { const V3& M = shape[n / 2]; const V3& M1 = shape[n / 2 + 1]; const float l = std::max(0.01f, hypotf(M1.x - M.x, M1.z - M.z));
            g_bedSamples.push_back({ M.x, M.z, (M1.x - M.x) / l, (M1.z - M.z) / l, ya + (yb - ya) * (n / 2) / (float)n }); }
        const float flat = j.mgr == 0xf908 ? 12.0f : 14.0f;
        for (int k = 0; k <= n; ++k) {
            const float t = (float)k / std::max(1, n), y = ya + (yb - ya) * t; const V3& P = shape[k];
            const float reach = bridge ? 13.0f : std::min(100.0f, flat + kBedSlope * (fabsf(y - eng::TerrainHeight(P.x, P.z)) + 3) + step);
            for (int cx = (int)ceilf((P.x - reach - ox) / step); cx <= (int)floorf((P.x + reach - ox) / step); ++cx)
                for (int cz = (int)ceilf((P.z - reach - oz) / step); cz <= (int)floorf((P.z + reach - oz) / step); ++cz) {
                    const float d = hypotf(ox + cx * step - P.x, oz + cz * step - P.z);
                    if (d > reach) continue;
                    if (bridge) {   // only cut, never fill: digging sank the low banks and the game refused it
                        // at the ends down to the deck (the second bridge of a pair was refused where its side of the
                        // slope stood 5..11 m above the deck, 2026-12-13), between them well under it
                        // (how far along the deck the texel itself lies: a texel dug under the span one step from an end pulled the
                        // ground at the end 2.4 m below the deck - the second bridge of a pair was refused, 2026-12-14)
                        const float al = ((ox + cx * step - j.a.x) * (j.b.x - j.a.x) + (oz + cz * step - j.a.z) * (j.b.z - j.a.z)) / std::max(1.0f, L);
                        const bool mid = std::min(al, L - al) > 15 + step; const float to = mid ? y - 4 : ya + (yb - ya) * std::clamp(al / L, 0.0f, 1.0f), g = eng::TerrainHeight(ox + cx * step, oz + cz * step);
                        // (inside the span by an end the cap holds even where the ground is low now: the approach road's
                        // bank raised it 0.4 m over the deck afterwards and the game saw a hill, 2026-12-14)
                        if (g > (mid ? y - 3 : to + 0.3f) || (!mid && al >= 0)) { auto u = under.emplace(std::make_pair(cx, cz), to).first; u->second = std::min(u->second, to); }
                        continue; }
                        // (beside a road the ground is never above it: interpolated between texels it stood through the
                        // surface where another road's bed was higher, user 2026-12-13)
                        if (d <= 10) { auto u = under.emplace(std::make_pair(cx, cz), y).first; u->second = std::min(u->second, y); }
                        auto f = cells.emplace(std::make_pair(cx, cz), Cell{ 1e9f, y, flat, -1e9f, 1e9f }).first; Cell& c = f->second;
                        if (d < c.d) { c.d = d; c.y = y; c.flat = flat; }
                        const float rise = std::max(0.0f, d - flat) / kBedSlope;
                        c.lo = std::max(c.lo, y - rise); c.hi = std::min(c.hi, y + rise);
                }
        }
        if (bridge) { j.ha = ya; j.hb = yb; j.absH = true; continue; }
        ++beds;
        // (a route piece lies on the ground levelled to its profile: given heights, the game took 2 of 279 pieces not at
        // all, 2026-12-12)
        if (!j.onBed && (fabsf(j.ha) > 0.5f || fabsf(j.hb) > 0.5f)) { j.ha = ya; j.hb = yb; j.absH = true; } else j.ha = j.hb = 0;   // the game lays it on the levelled ground
    }
    std::vector<V3> lv; float fill = 0, cut = 0;
    auto put = [&](int cx, int cz, float y) {
        const float x = ox + cx * step, z = oz + cz * step, g = eng::TerrainHeight(x, z);
        if (fabsf(y - g) < 0.05f || eng::Occupied(x, z)) return;
        for (auto& t : g_tunnels) {     // the cover over a tunnel is not dug away
            const float L = std::max(1.0f, hypotf(t.b.x - t.a.x, t.b.z - t.a.z)), ux = (t.b.x - t.a.x) / L, uz = (t.b.z - t.a.z) / L;
            const float along = (x - t.a.x) * ux + (z - t.a.z) * uz;
            // (another line's cutting may cross over a tunnel when 8 m of ground stay over it: a route crossing itself, in game 2026-12-15, got no bed over the tunnel - the piece there rode the uncut ground and was refused)
            if (y < g && along > 15 && along < L - 15 && fabsf((x - t.a.x) * uz - (z - t.a.z) * ux) < 13 && y - (t.ha + (t.hb - t.ha) * along / L) < 8.0f) return;
        }
        fill = std::max(fill, y - g); cut = std::max(cut, g - y);
        lv.push_back({ x, y, z }); };
    for (auto& p : g_bedExtra) {        // platforms (inside an interchange's ring): level too, not left as a slope of the beds round
        const std::pair<int, int> k{ (int)lroundf((p.x - ox) / step), (int)lroundf((p.z - oz) / step) };
        auto f = cells.emplace(k, Cell{ 0, p.y, 14.0f, p.y, p.y }).first;
        if (f->second.d > 8) { f->second.d = 0; f->second.y = p.y; }
    }
    g_bedExtra.clear();
    std::map<std::pair<int, int>, float> want;
    for (auto& c : cells) {
        const float x = ox + c.first.first * step, z = oz + c.first.second * step, g = eng::TerrainHeight(x, z);
        const Cell& q = c.second;
        float y = q.y;
        if (q.d > q.flat) { const float rise = (q.d - q.flat) / kBedSlope; y = q.lo <= q.hi ? std::clamp(g, q.lo, q.hi) : std::clamp(g, q.y - rise, q.y + rise); }
        want[c.first] = y;
    }
    // the tunnel mouths dug open (user 2026-12-13: "the entrances are buried, not to be seen"): the ground in front of
    // a mouth and a few metres in, down to the road - the cover starts behind it. (The built tunnel is itself one of
    // the "other lines" whose ground stays below, so the approach never reached its mouth.)
    std::map<std::pair<int, int>, float> mouth;
    for (auto& t : g_tunnels) for (int e = 0; e < 2; ++e) {
        const V3 &P = e ? t.b : t.a, &Q = e ? t.a : t.b; const float y = (e ? t.hb : t.ha) - 0.2f;
        const float L = std::max(1.0f, hypotf(Q.x - P.x, Q.z - P.z)), ux = (Q.x - P.x) / L, uz = (Q.z - P.z) / L;
        for (int cx = (int)ceilf((P.x - 28 - ox) / step); cx <= (int)floorf((P.x + 28 - ox) / step); ++cx)
            for (int cz = (int)ceilf((P.z - 28 - oz) / step); cz <= (int)floorf((P.z + 28 - oz) / step); ++cz) {
                const float x = ox + cx * step, z = oz + cz * step, along = (x - P.x) * ux + (z - P.z) * uz;
                if (along < -20 || along > 14 || fabsf((x - P.x) * uz - (z - P.z) * ux) > 13) continue;
                if (eng::TerrainHeight(x, z) > y && !(eng::Occupied(x, z) & 1)) mouth[{ cx, cz }] = y;
            }
    }
    for (auto& t : g_tunnels) for (int e = 0; e < 2; ++e) { const V3& P = e ? t.b : t.a; const float y = e ? t.hb : t.ha;
        auto m = mouth.find({ (int)lroundf((P.x - ox) / step), (int)lroundf((P.z - oz) / step) });
        Log("mouth %.0f %.0f: road height %.1f, ground %.1f, occupied %d, dug to %.1f (step %.1f)", P.x, P.z, y, eng::TerrainHeight(P.x, P.z), eng::Occupied(P.x, P.z), m == mouth.end() ? -1.0f : m->second, step); }
    for (auto& m : mouth) lv.push_back({ ox + m.first.first * step, m.second, oz + m.first.second * step });
    for (auto& c : cells) {
        if (mouth.count(c.first)) continue;
        const float x = ox + c.first.first * step, z = oz + c.first.second * step, g = eng::TerrainHeight(x, z), d = c.second.d;
        float y = want[c.first];
        if (d > c.second.flat) {                            // the slopes evened once with their neighbours
            float sum = y; int n = 1;
            for (int a = -1; a <= 1; ++a) for (int b = -1; b <= 1; ++b) { if (!a && !b) continue;
                auto f = want.find({ c.first.first + a, c.first.second + b });
                sum += f != want.end() ? f->second : eng::TerrainHeight(x + a * step, z + b * step); ++n; }
            y = 0.5f * y + 0.5f * sum / n;
        }
        {   auto u = under.find(c.first); if (u != under.end()) y = std::min(y, u->second); }
        if (nearLine(x, z, 9) && (d > 5 || fabsf(y - g) > 1)) continue;     // another line's ground stays (never buried)
        if (d > 5 && g < 0) continue;                                       // and the water beside
        put(c.first.first, c.first.second, y);
    }
    for (auto& u : under) { const float x = ox + u.first.first * step, z = oz + u.first.second * step;
        if (!cells.count(u.first) && !mouth.count(u.first) && eng::TerrainHeight(x, z) > u.second && !nearLine(x, z, 6)) put(u.first.first, u.first.second, u.second); }
    Log("bed: %d pieces, %d joints, %d texels (fill up to %.1f m, cut up to %.1f m), %d at tunnel mouths", beds, (int)N.size(), (int)lv.size(), fill, cut, (int)mouth.size());
    // trees on ground that moves go (user 2026-12-13: trees were left hanging in the air)
    std::map<int, std::vector<int>> rows;
    for (auto& p : lv) if (fabsf(p.y - eng::TerrainHeight(p.x, p.z)) > 0.3f) rows[(int)lroundf((p.z - oz) / step)].push_back((int)lroundf((p.x - ox) / step));
    std::vector<std::pair<V3, V3>> boxes;
    for (auto& r : rows) {
        std::vector<int>& v = r.second; std::sort(v.begin(), v.end()); const float z = oz + r.first * step;
        for (size_t i = 0, j = 0; i < v.size(); i = j + 1) {
            for (j = i; j + 1 < v.size() && v[j + 1] <= v[j] + 1 && v[j + 1] - v[i] < 6; ++j) {}
            boxes.push_back({ { ox + v[i] * step - step / 2, 0, z - step / 2 }, { ox + v[j] * step + step / 2, 0, z + step / 2 } });
        }
    }
    if (!boxes.empty()) eng::RequestTreeDelete(boxes);      // (the ground waits for it: LevelTick)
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
            const bool cont = (!j.mgr || j.mgr == 0xf908) && hypotf(j.a.x - eP.x, j.a.z - eP.z) < 0.5f;
            const float L = hypotf(j.b.x - j.a.x, j.b.z - j.a.z);
            std::vector<V3> sh; V3 tE;
            // a railway bend too (user 2026-12-14): the game's arc piece took a direction from the wrong place - a stale one, snap found no
            // standing end for rails (all 40 logged calls "snap objs 0") - and every bend came out 3-7 m inside the plan with kinks of 5-17 deg.
            // Straight chords of 10-14 m laid on the plan's arc follow it within 0.3 m, joints turn 5-9 deg
            const bool railBend = j.mgr == 0xf908 && j.curve && j.lineType != 10 && j.lineType != 20 && L > 14 && g_infChordBends;
            const int k = railBend ? std::max(2, (int)floorf(L / 11)) : j.lineType == 8 && j.curve && cont && L > 30 ? std::max(2, (int)ceilf(L / 20)) : 1;
            PieceShape(j.a, j.b, j.curve && cont, tP, std::max(k, 2), sh, tE, 0);
            if ((j.lineType == 8 || railBend) && j.curve) {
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
        for (auto& t : tun) t.retry = true;      // (no halves: a refused tunnel was built as two halves one after the other, the first stayed standing and blocked every retry with 1108, in game 2026-12-15)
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
            // (built backwards, each arc starts with the REVERSED end heading of its planned shape: without it the game had no tangent there and
            // drew its own 35 / 50 m bend and a straight - the built bends cut the plan's by 3-7 m, shapecheck 2026-12-14)
            for (size_t k = i; k < e; ++k) { auto& j = rest[k];
                const float cx = j.b.x - j.a.x, cz = j.b.z - j.a.z, cl = std::max(0.01f, hypotf(cx, cz)); const V3 ch{ cx / cl, 0, cz / cl };
                const bool known = j.curve && (j.sdx != 0 || j.sdz != 0); const V3 st = known ? V3{ j.sdx, 0, j.sdz } : ch;
                V3 en = ch; if (known) { const float d = st.x * ch.x + st.z * ch.z; en = { 2 * d * ch.x - st.x, 0, 2 * d * ch.z - st.z }; }
                if (j.curve && (j.edx != 0 || j.edz != 0)) en = { j.edx, 0, j.edz };       // (the plan's true end heading)
                j.edx = -st.x; j.edz = -st.z; j.sdx = -en.x; j.sdz = -en.z; }
            for (size_t k = i; k < e; ++k) { auto& j = rest[k]; std::swap(j.a, j.b); std::swap(j.ha, j.hb); j.curve = true; j.noSnap = ((j.noSnap & 1) << 1) | ((j.noSnap & 2) >> 1); }
            ++turned;
        }
        if (turned) Log("embankments: %d rail stretches built from the tunnel portal outwards", turned);
        // the tunnel comes out of the hill (in game 2026-12-14): the game draws a tunnel's box only where it stands above the ground, so
        // ends 4 m under it left no portal at all, while a tunnel ending AT the ground (the player's tool does that: "valid" with both ends
        // at ground level) shows its box and portal. The tunnel's end moves out along the straight approach piece to where the track
        // meets the ground; the approach piece is cut there
        int out = 0; g_tunPlain = tun; g_tunUndo.clear();
        for (auto& t : tun) for (int e = 0; e < 2; ++e) {
            V3& E = e ? t.b : t.a; float& hE = e ? t.hb : t.ha; const V3 O = e ? t.a : t.b; const float hO = e ? t.ha : t.hb;
            const float Lt = std::max(1.0f, hypotf(O.x - E.x, O.z - E.z)), tx = (O.x - E.x) / Lt, tz = (O.z - E.z) / Lt;
            for (auto& r : rest) {
                const eng::InstantJob rWas = r;
                if (r.kind == 1 && r.mgr == 0xf908 && r.curve && (same(r.b, E, 0.6f) || same(r.a, E, 0.6f))) Log("tunnel end %.0f %.0f: its approach piece is an arc", E.x, E.z);
                if (!(r.kind == 1 && r.mgr == 0xf908 && r.lineType != 10 && r.lineType != 20)) continue;       // (a straight 23.5 m piece at the portal is flagged an arc too)
                const bool atB = same(r.b, E, 0.6f), atA = same(r.a, E, 0.6f); if (!atA && !atB) continue;
                Log("tunnel end %.0f %.0f: approach piece %.0f %.0f -> %.0f %.0f, %.0f m%s", E.x, E.z, r.a.x, r.a.z, r.b.x, r.b.z, hypotf(r.b.x - r.a.x, r.b.z - r.a.z), r.curve ? " arc" : "");
                const V3 fv = atB ? r.a : r.b; const float hFar = atB ? r.ha : r.hb, hNear = atB ? r.hb : r.ha;
                const float Lp = hypotf(fv.x - E.x, fv.z - E.z); if (Lp < 18) continue;
                Log("  collinear %.4f, depth at the far end of the piece %.1f m", ((E.x - fv.x) * tx + (E.z - fv.z) * tz) / Lp, eng::TerrainHeight(fv.x, fv.z) - (eng::TerrainHeight(fv.x, fv.z) + hFar));
                if (((E.x - fv.x) * tx + (E.z - fv.z) * tz) / Lp < 0.9976f) continue;        // (straight on into the tunnel, within 4 deg)
                const float yFar = eng::TerrainHeight(fv.x, fv.z) + hFar, yE = eng::TerrainHeight(E.x, E.z) + hNear;
                float at = -1;
                for (float u = 1; u <= Lp - 10.5f; u += 0.5f) { const float x = E.x + (fv.x - E.x) * u / Lp, z = E.z + (fv.z - E.z) * u / Lp;
                    if (eng::TerrainHeight(x, z) - (yE + (yFar - yE) * u / Lp) <= 0.15f) { at = u; break; } }
                if (at < 0) continue;
                V3 S{ E.x + (fv.x - E.x) * at / Lp, 0, E.z + (fv.z - E.z) * at / Lp }; S.y = eng::TerrainHeight(S.x, S.z);
                const float yS = yE + (yFar - yE) * at / Lp, yO = eng::TerrainHeight(O.x, O.z) + hO;
                bool ok = true;     // the tunnel from S must stay under the ground (never above it between the ends)
                for (float u = 6; u < Lt - 6 && ok; u += 6) ok = eng::TerrainHeight(S.x - (S.x - O.x) * u / Lt, S.z - (S.z - O.z) * u / Lt) - (yS + (yO - yS) * u / Lt) > 0.3f;
                if (!ok) continue;
                (atB ? r.b : r.a) = S; (atB ? r.hb : r.ha) = yS - S.y; E = S; hE = yS - S.y; t.groundOnly = 1; ++out; g_tunUndo.push_back({ (size_t)(&t - &tun[0]), (size_t)(&r - &rest[0]), rWas }); break;
            }
        }
        if (out) Log("embankments: %d tunnel ends brought out to the ground (the portal shows only where the box stands above it)", out);
        for (auto& j : tun) { j.ha += eng::TerrainHeight(j.a.x, j.a.z); j.hb += eng::TerrainHeight(j.b.x, j.b.z); j.absH = true; }
        for (auto& j : g_tunPlain) { j.ha += eng::TerrainHeight(j.a.x, j.a.z); j.hb += eng::TerrainHeight(j.b.x, j.b.z); j.absH = true; }
        g_tunnels = tun; g_tunRest = rest; g_tunWait = true;
        g_tunSend = tun; g_tunHold = PreDigMouths(tun);       // (the game bakes a tunnel's box where it stands above the ground when it is built: the cuttings in front of the mouths first)
        if (!g_tunHold) eng::QueueInstant(tun);
        g_tunAsked.clear(); for (size_t k = 0; k < tun.size(); ++k) g_tunAsked.push_back((int)k); g_tunTry = 0; g_tunSent = GetTickCount();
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
// the ground already is what a piece will lie on (heights ya -> yb), 5 m either side: elsewhere the bed is levelled
// first and the game's test on the raw ground means nothing (on a slope it put hundreds of false crosses, 2026-12-12)
static bool GroundReady(const V3& a, const V3& b, float ya, float yb) {
    const float ex = b.x - a.x, ez = b.z - a.z, el = std::max(0.1f, hypotf(ex, ez));
    for (int q = 0; q <= 2; ++q) for (float w : { -5.0f, 5.0f })
        if (fabsf(eng::TerrainHeight(a.x + ex * q / 2 - ez / el * w, a.z + ez * q / 2 + ex / el * w) - (ya + (yb - ya) * q / 2)) > 0.6f) return false;
    return true;
}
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
                if (j.kind == 18 && !GroundReady(p.a, p.b, p.a.y + p.ha, p.b.y + p.hb)) j.kind = 0;
                jobs.push_back(j);
            }
        }
    }
    if (g_icOpen) PlanJobsIc(jobs);
    size_t h = jobs.size();
    for (auto& j : jobs) h = h * 1000003u + (size_t)(j.a.x * 10) * 31 + (size_t)(j.a.z * 10) * 17 + (size_t)(j.b.x * 10) * 7 + (size_t)(j.b.z * 10) + j.lineType;
    return h;
}
// what the game did not take even after the retries (something on the ground it does not show): crossed on the map
// and counted in the panel, never left unsaid (user 2026-12-12: "no broken-off stubs")
static void PlanRefused(const std::vector<eng::InstantJob>& refused) {
    for (auto& j : refused) g_planBad.push_back({ j.a, j.b });
    char t[200]; snprintf(t, sizeof(t), T("Игра не приняла кусков: %d — они отмечены крестиком, достройте их вручную."), (int)refused.size());
    g_infNote += "\n"; g_infNote += t;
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
// the track at a tunnel's end follows the tunnel: from the mouth's new height (the job loop moved it to where the game takes it) the joints of the connected plain pieces
// ramp to their planned height over at least 60 m and at most 8 %, else the old plan's trench / bank of up to 14 m would have been one piece's step (in game 2026-12-15 the
// pieces beside a lifted mouth were refused and stood 10 m off the plan)
static void RampFromMouth(std::vector<eng::InstantJob>& rest, const V3& E, float yE) {
    auto same = [](const V3& p, const V3& q) { return hypotf(p.x - q.x, p.z - q.z) < 0.6f; };
    auto plain = [](const eng::InstantJob& r) { return r.kind == 1 && r.mgr == 0xf908 && r.lineType != 10 && r.lineType != 20; };
    struct St { size_t idx; bool atA; }; std::vector<St> ch; std::vector<char> used(rest.size(), 0); V3 cur = E;
    while (ch.size() < 14) { int f = -1; bool atA = false;
        for (size_t i = 0; i < rest.size() && f < 0; ++i) if (plain(rest[i]) && !used[i]) { if (same(rest[i].a, cur)) { f = (int)i; atA = true; } else if (same(rest[i].b, cur)) { f = (int)i; atA = false; } }
        if (f < 0) break; used[f] = 1; ch.push_back({ (size_t)f, atA }); cur = atA ? rest[f].b : rest[f].a; }
    if (ch.empty()) return;
    std::vector<float> d(ch.size() + 1, 0), yp(ch.size() + 1, 0);
    for (size_t k = 0; k < ch.size(); ++k) { const auto& r = rest[ch[k].idx]; const V3 &nr = ch[k].atA ? r.a : r.b, &fr = ch[k].atA ? r.b : r.a;
        const float hn = ch[k].atA ? r.ha : r.hb, hf = ch[k].atA ? r.hb : r.ha;
        if (k == 0) yp[0] = eng::TerrainHeight(nr.x, nr.z) + hn;
        yp[k + 1] = eng::TerrainHeight(fr.x, fr.z) + hf; d[k + 1] = d[k] + hypotf(fr.x - nr.x, fr.z - nr.z); }
    size_t n = ch.size(); for (size_t k = 1; k <= ch.size(); ++k) if (d[k] >= 60 && fabsf(yp[k] - yE) / d[k] <= 0.08f) { n = k; break; }
    for (size_t k = 0; k < n; ++k) { auto& r = rest[ch[k].idx];
        const float yn = k == 0 ? yE : yE + (yp[n] - yE) * d[k] / d[n], yf = yE + (yp[n] - yE) * d[k + 1] / d[n];
        const V3 &nr = ch[k].atA ? r.a : r.b, &fr = ch[k].atA ? r.b : r.a;
        (ch[k].atA ? r.ha : r.hb) = yn - eng::TerrainHeight(nr.x, nr.z); (ch[k].atA ? r.hb : r.ha) = yf - eng::TerrainHeight(fr.x, fr.z); }
}
static void EmbankmentTick() {
    PlanProbeTick();
    LateRetryTick();
    if (g_tunHold) { if (eng::LevelPending()) return; g_tunHold = false; eng::QueueInstant(g_tunSend); g_tunSent = GetTickCount(); return; }
    if (g_tunWait && !eng::InstantBusy() && GetTickCount() - g_tunSent > 6000) {
        std::vector<int> codes; eng::InstantResults(codes); std::vector<int> bad;
        for (size_t k = 0; k < g_tunAsked.size(); ++k) {
            if (k < codes.size() && codes[k] == 1) {
                eng::InstantJob& T = g_tunnels[g_tunAsked[k]]; float ya = 0, yb = 0;
                if (eng::InstantTunnelHeights(k, ya, yb)) {      // (the job loop moved the mouths to where the game takes them: the tunnel and the track at its ends follow)
                    const float dA = ya - T.ha, dB = yb - T.hb; T.ha = ya; T.hb = yb;
                    if (fabsf(dA) > 0.05f) RampFromMouth(g_tunRest, T.a, ya);
                    if (fabsf(dB) > 0.05f) RampFromMouth(g_tunRest, T.b, yb);
                    }
                else { T.ha += g_tunDelta; T.hb += g_tunDelta; } }   // (built where it was asked: the bed follows)
            else bad.push_back(g_tunAsked[k]); }
        g_tunDelta = 0;
        if (!bad.empty() && g_tunTry < 2) {
            static const float kDeeper[2] = { 0.0f, -1.5f };
            const float d = kDeeper[g_tunTry++]; std::vector<eng::InstantJob> again;
            int undone = 0;   // (a refused tunnel goes back to where the plan had its ends: the ones brought out to the ground were refused where the slope sideways was steep, 176 / 25 in game 2026-12-15)
            if (g_tunTry == 1) for (int k : bad) { bool any = false; for (size_t q = g_tunUndo.size(); q-- > 0;) { const auto& u = g_tunUndo[q]; if ((int)u.tun == k && u.rest < g_tunRest.size()) { g_tunRest[u.rest] = u.was; any = true; } }
                if (any && (size_t)k < g_tunPlain.size()) { g_tunnels[k] = g_tunPlain[k]; ++undone; } }
            if (undone) Log("tunnels: %d refused ones put back to the plan's ends", undone);
            for (int k : bad) { eng::InstantJob j = g_tunnels[k]; j.ha += d; j.hb += d; again.push_back(j); }
            Log("tunnels: %d refused, asked again (round %d, ends %.1f m deeper)", (int)bad.size(), g_tunTry, -d);
            g_tunAsked = bad; g_tunDelta = d; g_tunSent = GetTickCount();
            if (undone) { g_tunSend = again; g_tunHold = PreDigMouths(again); if (g_tunHold) return; }       // (the plan's own ends are dug open in front first: their box shows)
            eng::QueueInstant(again); return;
        }
        if (!bad.empty()) Log("tunnels: %d still refused after %d more tries", (int)bad.size(), g_tunTry);
        {   // (user 2026-12-13: "the tunnels - who knows whether there are any"): say how many stand. A tunnel the game will not take
            // (its ground cover too thin to one side: 'tunnel above ground') becomes an open cutting along the same line - plain rail
            // pieces on the levelled bed, the track runs on instead of ending at the hill
            int cut = 0;
            if (!bad.empty()) {
                const eng::InstantJob* tpl = nullptr;
                for (auto& r : g_tunRest) if (r.kind == 1 && r.mgr == 0xf908 && r.lineType != 10 && r.lineType != 20) { tpl = &r; break; }
                if (tpl) {
                    const eng::InstantJob base = *tpl; std::vector<char> drop(g_tunnels.size(), 0);
                    std::vector<eng::InstantJob> tooDeep;
                    for (int k : bad) {
                        const eng::InstantJob t = g_tunnels[k];
                        {   float deepest = 0; const float Lt = std::max(1.0f, hypotf(t.b.x - t.a.x, t.b.z - t.a.z));      // (a cutting over 25 m deep is not made)
                            for (float u = 0; u <= Lt; u += 10) { const float f = u / Lt; deepest = std::max(deepest, eng::TerrainHeight(t.a.x + (t.b.x - t.a.x) * f, t.a.z + (t.b.z - t.a.z) * f) - (t.ha + (t.hb - t.ha) * f)); }
                            if (deepest > 25) { tooDeep.push_back(t); continue; } } const float L = std::max(1.0f, hypotf(t.b.x - t.a.x, t.b.z - t.a.z)); const int n = std::max(1, (int)ceilf(L / 60));
                        for (int q = 0; q < n; ++q) {
                            eng::InstantJob j = base; const float u0 = (float)q / n, u1 = (float)(q + 1) / n;
                            j.a = { t.a.x + (t.b.x - t.a.x) * u0, 0, t.a.z + (t.b.z - t.a.z) * u0 }; j.b = { t.a.x + (t.b.x - t.a.x) * u1, 0, t.a.z + (t.b.z - t.a.z) * u1 };
                            j.a.y = eng::TerrainHeight(j.a.x, j.a.z); j.b.y = eng::TerrainHeight(j.b.x, j.b.z);
                            j.ha = t.ha + (t.hb - t.ha) * u0 - j.a.y; j.hb = t.ha + (t.hb - t.ha) * u1 - j.b.y;   // (relative to the ground, as the plan's pieces)
                            j.absH = false; j.curve = false; j.noSnap = 0; j.retry = false; j.chain = -1; g_tunRest.push_back(j);
                        }
                        drop[k] = 1; ++cut;
                    }
                    std::vector<eng::InstantJob> keep; for (size_t k = 0; k < g_tunnels.size(); ++k) if (!drop[k]) keep.push_back(g_tunnels[k]);
                    g_tunnels = keep;
                    if (!tooDeep.empty()) PlanRefused(tooDeep);
                } else { std::vector<eng::InstantJob> still; for (int k : bad) still.push_back(g_tunnels[k]); PlanRefused(still); }
            }
            char t[200]; snprintf(t, sizeof(t), T("Тоннелей: %d, из них построено %d, вместо отклонённых игрой - открытые выемки: %d."), (int)g_tunnels.size() + cut, (int)g_tunnels.size(), cut);
            g_infNote += "\n"; g_infNote += t; Log("tunnels: %d planned, %d built, %d replaced by cuttings", (int)g_tunnels.size() + cut, (int)g_tunnels.size(), cut); }
        g_tunWait = false; BuildWithEmbankments(g_tunRest); g_tunRest.clear(); return; }
    if (!g_embWait || eng::LevelPending()) return;
    g_embWait = false; QueueWithLateRetry(g_embJobs);
    Log("embankments: ground ready after %lu ms, %d pieces queued", GetTickCount() - g_embT, (int)g_embJobs.size()); g_embJobs.clear();
}
static void PieceShape(const V3& a, const V3& b, bool arc, const V3& t, int n, std::vector<V3>& out, V3& tEnd, float bendR);
// Rail signals along one built line (pieces in travel order). Double track: one-way block signals every g_infBlock m, a
// chain signal before a station or a switch (a train waits there only if it cannot get through), an ordinary one after.
// Single track: two-way signals at stations and switches only - a signal in the middle would let two trains meet head on; they are chain signals (see below).
static int InfSignalJobs(const std::vector<InfPiece>& line, bool oneWay, std::vector<eng::InstantJob>& jobs) {
    struct Pt { V3 p; float s; bool off; };                // off: on a bridge or in a tunnel
    std::vector<Pt> pts; std::vector<std::pair<float, bool>> spots;   // (distance along the line, chain)
    std::vector<V3> out; V3 t{ 0, 0, 0 }, te{}; float s = 0;
    for (const auto& p : line) {
        const float len = hypotf(p.b.x - p.a.x, p.b.z - p.a.z);
        if (!pts.empty() && hypotf(p.a.x - pts.back().p.x, p.a.z - pts.back().p.z) > 2) {   // a gap: a station stands there
            spots.push_back({ s - 60, true }); spots.push_back({ s + 60, false }); t = { 0, 0, 0 };
        }
        if (p.join == 1 || p.join == 2) spots.push_back(pts.empty() ? std::make_pair(s + len + 30, false) : std::make_pair(s - 30, true));
        PieceShape(p.a, p.b, p.curve, t, std::max(2, (int)(len / 4)), out, te, 0); t = te;
        for (size_t k = pts.empty() ? 0 : 1; k < out.size(); ++k) {
            if (!pts.empty()) s += hypotf(out[k].x - pts.back().p.x, out[k].z - pts.back().p.z);
            pts.push_back({ out[k], s, p.bridge || p.tunnel });
        }
    }
    if (pts.size() < 2) return 0;
    if (oneWay) {                                          // the plain line between them
        const size_t fixed = spots.size();
        for (float d = g_infBlock; d < s - 100; d += g_infBlock) {
            bool close = false; for (size_t k = 0; k < fixed; ++k) close |= fabsf(spots[k].first - d) < 100;
            if (!close) spots.push_back({ d, false });
        }
    }
    int n = 0;
    for (auto& [d, chain] : spots) {
        if (d < 30 || d > s - 30) continue;
        size_t k = 1; while (k + 1 < pts.size() && (pts[k].s < d || pts[k].off)) ++k;   // the first point from d on the ground
        if (pts[k].off || pts[k].s > s - 30) continue;
        eng::InstantJob j; j.kind = 22; j.a = pts[k].p; j.arg = chain || !oneWay ? 1 : 0;   // single track: chain both ways, a train enters only when it can leave
        if (oneWay) { const float tx = pts[k].p.x - pts[k - 1].p.x, tz = pts[k].p.z - pts[k - 1].p.z, l = std::max(0.01f, hypotf(tx, tz)); j.b = { tx / l, 0, tz / l }; }
        jobs.push_back(j); ++n;
    }
    return n;
}
static void InfBuild() {
    std::vector<eng::InstantJob> jobs;
    std::vector<eng::InstantJob> icJobs;
    std::vector<eng::InstantJob> selfIc;                // interchanges at the route's own crossings: built first, the route's
    // biarc joins then continue their line ends (the game takes an arc's start direction from the piece built there)
    // one-lane lines crossing themselves get an interchange even with the switch off: at grade the short links between
    // the crossings were refused in every round (user 2026-12-05: "auto interchange")
    const bool oneLane = g_infOneWay && g_infOneWayKind == 0 && g_infParallel;
    if ((g_infAutoIc || oneLane) && g_infNet == 0) IcAutoSelf(g_infRoute, g_infParallel ? &g_infRoute2 : nullptr, selfIc);
    if (g_infAutoIc && g_infNet == 0) IcAutoForRoute(g_infRoute, g_infParallel ? &g_infRoute2 : nullptr, icJobs);
    if (g_infNet == 0 && InfLateSplit()) InfSplitCrossings(g_infRoute, g_infRoute2);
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
    V3 prevEnd{ 1e9f, 0, 1e9f }; V3 tanNow{ 1, 0, 0 }, tanEnd{ 1e9f, 0, 1e9f };      // (the plan's heading carried along the pieces, as InfShapes does)
    auto carryTangent = [&](const InfPiece& p, eng::InstantJob& j) -> bool {      // true: this arc starts a run and needs a straight lead-in
        const float cx = p.b.x - p.a.x, cz = p.b.z - p.a.z, cl = std::max(0.01f, hypotf(cx, cz)); const V3 ch{ cx / cl, 0, cz / cl };
        const bool first = hypotf(p.a.x - tanEnd.x, p.a.z - tanEnd.z) > 0.5f, tr = InfTrue(p);
        if (!p.curve || first) tanNow = ch;
        const V3 st = tr && p.curve ? V3{ cosf(p.th0), 0, sinf(p.th0) } : tanNow;
        if (p.curve && !p.rev) { j.sdx = st.x; j.sdz = st.z; if (tr) { j.edx = cosf(p.th1); j.edz = sinf(p.th1); } }
        if (tr) tanNow = { cosf(p.th1), 0, sinf(p.th1) };
        else if (p.curve && !first) { const float d = st.x * ch.x + st.z * ch.z; tanNow = { 2 * d * ch.x - st.x, 0, 2 * d * ch.z - st.z }; } else tanNow = ch;
        tanEnd = p.b;
        return p.curve && !p.rev && !p.bridge && !p.tunnel && first && tr && st.x * ch.x + st.z * ch.z < 0.9995f; };
    // the game continues the direction of the piece it starts on; a run starting with a bend (the search's first piece is often one) got none and
    // the whole chain after it lay on other circles than the plan's - a straight lead-in of 12 m along the true heading gives it one
    auto leadIn = [&](const eng::InstantJob& j) { eng::InstantJob l = j; l.curve = false; l.sdx = l.sdz = l.edx = l.edz = 0; l.noSnap = 0; l.retry = false;
        const float ya = eng::TerrainHeight(j.a.x, j.a.z) + j.ha; l.b = j.a; l.a = { j.a.x - j.sdx * 12, 0, j.a.z - j.sdz * 12 }; l.a.y = eng::TerrainHeight(l.a.x, l.a.z);
        l.ha = ya - l.a.y; l.hb = j.ha; return l; };
    float owSign = InfOwSign();
    // (the arc after the switch piece starts where that piece ends, with its heading: a straight lead-in of 12 m there lay along the switch piece and, at a pair joined to a pair,
    // crossed the other line - refused 1114 - or stood as a zigzag at the switch, user 2026-12-15)
    for (auto& p : g_infRoute) if (p.join == 1 && !p.bridge && !p.tunnel) { tanEnd = p.b; tanNow = { cosf(p.th1), 0, sinf(p.th1) }; if (!InfTrue(p)) { const float cx = p.b.x - p.a.x, cz = p.b.z - p.a.z, cl = std::max(0.01f, hypotf(cx, cz)); tanNow = { cx / cl, 0, cz / cl }; } }
    for (auto& p : g_infRoute) {
        if (p.join) continue;
        const bool rail = g_infNet == 1;
        const InfKind& k = p.tunnel ? (rail ? InfRailTunnel() : kInfRoadTunnels[g_infTunnelKind])
                         : p.bridge ? (rail ? InfRailBridge() : kInfBridgeKinds[g_infBridgeKind])
                         : (rail ? kInfRails[g_infRailKind] : kInfRoads[g_infKind]);
        eng::InstantJob j; j.kind = 1; j.mgr = rail ? 0xf908 : 0; j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.a = p.a; j.b = p.b; j.ha = p.ha; j.hb = p.hb; j.design = true; j.onBed = !p.bridge && !p.tunnel;   // (the profile is the plan's)
        j.curve = p.curve; const bool needLead = carryTangent(p, j);        // rail: an arc continuing the previous piece, as the game's rail tool draws; road: the rounded corners
        if (p.rev) { std::swap(j.a, j.b); std::swap(j.ha, j.hb); j.curve = false; }   // ends in the middle of a game road: built from there
        if (!rail && !p.rev) j.noSnap = InfSnapMask(j.a, j.b, prevEnd, &g_infRoute);   // free route ends not snapped (it refused them within ~35 m of another road, 2026-12-01)
        prevEnd = j.b; j.retry = !rail;
        InfOneWayJob(j, p, owSign);
        if (needLead) jobs.push_back(leadIn(j));
        jobs.push_back(j);
    }
    // "opposite direction": the line is drawn from its far end - only where direction matters (one-lane one-way road,
    // rail); the game refused every arc piece drawn backwards (in-game 2026-11-29: 5 of 5), so those arcs become
    // three straight chords
    const bool oneWay = g_infNet == 1 || kInfRoads[g_infKind].type == 8;
    const bool rev = g_infOpposite && oneWay && !(g_infOneWay && g_infParallel && g_infNet == 0);   // (one-way flag set instead)
    std::vector<InfPiece> par;
    // the plan's headings along the parallel line (forward order, tangents carried as InfShapes does): a line built from its far end starts
    // each arc with the REVERSED end heading of its forward piece (carrying the chord instead bent every bend of the built line, shapecheck 2026-12-14)
    std::vector<V3> tS2, tE2; {
        V3 t{ 1, 0, 0 };
        for (size_t k = 0; k < g_infRoute2.size(); ++k) { const InfPiece& p = g_infRoute2[k]; const float cx = p.b.x - p.a.x, cz = p.b.z - p.a.z, cl = std::max(0.01f, hypotf(cx, cz)); const V3 ch{ cx / cl, 0, cz / cl };
            const bool first = k == 0 || hypotf(p.a.x - g_infRoute2[k - 1].b.x, p.a.z - g_infRoute2[k - 1].b.z) > 0.5f;
            if (!p.curve || first) t = ch; if (InfTrue(p) && p.curve) t = { cosf(p.th0), 0, sinf(p.th0) }; tS2.push_back(t);
            if (InfTrue(p)) t = { cosf(p.th1), 0, sinf(p.th1) }; else if (p.curve && !first) { const float d = t.x * ch.x + t.z * ch.z; t = { 2 * d * ch.x - t.x, 0, 2 * d * ch.z - t.z }; } else t = ch; tE2.push_back(t); } }
    for (size_t q = 0; q < g_infRoute2.size(); ++q) {
        const size_t fi = rev ? g_infRoute2.size() - 1 - q : q;
        InfPiece p = g_infRoute2[fi];
        p.sd = rev ? V3{ -tE2[fi].x, 0, -tE2[fi].z } : tS2[fi]; p.ed = rev ? V3{ -tS2[fi].x, 0, -tS2[fi].z } : tE2[fi];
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
    prevEnd = { 1e9f, 0, 1e9f }; tanEnd = { 1e9f, 0, 1e9f }; owSign = -owSign;
    for (size_t q = 0; q < par.size(); ++q) {               // the parallel line, after the main one
        InfPiece p = par[q]; const bool rail = g_infNet == 1;
        if (p.join) continue;
        const InfKind& k = p.tunnel ? (rail ? InfRailTunnel() : kInfRoadTunnels[g_infTunnelKind])
                         : p.bridge ? (rail ? InfRailBridge() : kInfBridgeKinds[g_infBridgeKind])
                         : (rail ? kInfRails[g_infRailKind] : kInfRoads[g_infKind2 >= 0 ? g_infKind2 : g_infKind]);
        eng::InstantJob j; j.kind = 1; j.mgr = rail ? 0xf908 : 0; j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.a = p.a; j.b = p.b; j.ha = p.ha; j.hb = p.hb; j.design = true; j.onBed = !p.bridge && !p.tunnel;   // (the profile is the plan's)
        j.curve = p.curve; bool needLead2 = false;
        if (p.curve && !p.rev) { j.sdx = p.sd.x; j.sdz = p.sd.z; j.edx = p.ed.x; j.edz = p.ed.z;
            const bool first2 = q == 0 || hypotf(par[q - 1].b.x - p.a.x, par[q - 1].b.z - p.a.z) > 0.5f; const float cx = p.b.x - p.a.x, cz = p.b.z - p.a.z, cl = std::max(0.01f, hypotf(cx, cz));
            needLead2 = first2 && !p.bridge && !p.tunnel && (p.sd.x * cx + p.sd.z * cz) / cl < 0.9995f; }
        if (p.rev) { std::swap(j.a, j.b); std::swap(j.ha, j.hb); j.curve = false; }   // ends in the middle of a game road: built from there
        if (!rail && !p.rev) j.noSnap = InfSnapMask(j.a, j.b, prevEnd, &g_infRoute2);   // free route ends not snapped (it refused them within ~35 m of another road, 2026-12-01)
        prevEnd = j.b; j.retry = !rail;
        InfOneWayJob(j, p, owSign);
        if (needLead2) jobs.push_back(leadIn(j));
        jobs.push_back(j);
    }
    if (g_infNet == 0 && g_infParallel) for (size_t q = 0; q < g_infMid.size(); ++q) {   // the track between the carriageways
        const InfKind& k = kInfRails[g_infRailKind];
        eng::InstantJob j; j.kind = 1; j.mgr = 0xf908; j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.a = g_infMid[q].a; j.b = g_infMid[q].b; j.curve = q > 0;
        jobs.push_back(j);
    }
    jobs.insert(jobs.end(), icJobs.begin(), icJobs.end());   // the interchanges after the route (their bridges over the roads)
    int signals = 0;
    if (g_infNet == 1 && g_infSignals) {                   // after every track piece of the queue
        const bool two = g_infParallel && !par.empty();
        signals += InfSignalJobs(g_infRoute, two, jobs);
        if (two) signals += InfSignalJobs(par, true, jobs);
        Log("infrastructure: %d rail signals queued (%s, blocks of %.0f m)", signals, two ? "double track" : "single track", g_infBlock);
    }
    BuildWithEmbankments(jobs);
    char t[96]; snprintf(t, sizeof(t), T("В очереди %d кусков дороги"), (int)jobs.size() - signals); g_infNote += "\n"; g_infNote += t;
    if (signals) { snprintf(t, sizeof(t), T("Семафоров: %d"), signals); g_infNote += "\n"; g_infNote += t; }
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
    else {      // the tracks in two groups, with the game's icons
        const InfKind& cur = kInfRails[g_infRailKind];
        if (void* ic = Icon(cur.tool)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(26, 26)); FlowSameLine(); }
        ImGui::SetNextItemWidth(FitW(230));
        if (ImGui::BeginCombo(T("вид"), T(cur.name))) {
            for (int k = 0; k < INF_N(kInfRails); ++k) {
                if (k == 0) ImGui::SeparatorText(T("Железная дорога"));
                if (strstr(kInfRails[k].tool, "metro") && (k == 0 || !strstr(kInfRails[k - 1].tool, "metro"))) ImGui::SeparatorText(T("Метро"));
                ImGui::PushID(k);
                if (void* ic = Icon(kInfRails[k].tool)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(24, 24)); FlowSameLine(); }
                if (ImGui::Selectable(T(kInfRails[k].name), k == g_infRailKind, 0, ImVec2(0, 24))) { g_infRailKind = k; g_infRoute.clear(); }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
    }
    if (ImGui::Checkbox(T("мосты через воду и лощины"), &g_infBridgeOn)) g_infRoute.clear();
    if (g_infBridgeOn) { if (g_infNet == 0) kindCombo(T("мост"), g_infBridgeKind, kInfBridgeKinds, INF_N(kInfBridgeKinds)); else {   // only the bridges that suit the track (metro / overhead wire / plain)
        int first, n; InfRailBridgeRange(first, n); const int was = (int)(&InfRailBridge() - kInfRailBridges) - first; int cur = was;
        kindCombo(T("мост"), cur, kInfRailBridges + first, n);
        if (cur != was) { g_infRailBridge = n == 3 ? cur + 1 : cur; g_infRoute.clear(); } } }
    if (ImGui::Checkbox(T("тоннели через холмы"), &g_infTunnelOn)) g_infRoute.clear();
    ImGui::SetItemTooltip("%s", T("Тоннель — прямой, от 80 м, там, где над путём не меньше 10 м земли и обход или подъём дороже. Порталы на 4 м ниже земли, подъезды к ним игра прокапывает сама."));
    if (g_infTunnelOn && g_infNet == 0) kindCombo(T("тоннель"), g_infTunnelKind, kInfRoadTunnels, INF_N(kInfRoadTunnels));
    if (g_infNet == 1) {
        ImGui::TextDisabled("%s", T("Ж/д: уклон режима × 0,35 (не больше 3,5 %), повороты плавнее."));
        if (ImGui::Checkbox(T("расставить семафоры"), &g_infSignals)) SettingsSave();
        ImGui::SetItemTooltip("%s", T("Двойной путь: односторонние проходные сигналы через каждый блок-участок, цепной перед станцией и стрелкой. Одиночный путь: двусторонние цепные только у станций и стрелок — сигнал посреди перегона запер бы встречные поезда."));
        if (g_infSignals) {
            ImGui::Indent(); ImGui::SetNextItemWidth(std::min(140.0f, ImGui::GetContentRegionAvail().x * 0.45f));
            if (ImGui::SliderFloat(NL(T("блок-участок, м")), &g_infBlock, 200, 1000, "%.0f")) g_infBlock = std::clamp(g_infBlock, 200.0f, 1000.0f);
            if (ImGui::IsItemDeactivatedAfterEdit()) SettingsSave();
            ImGui::Unindent();
        }
        if (ImGui::Checkbox(T("станции в промежуточных точках"), &g_infStations)) g_infRoute.clear();
        if (g_infStations) {
            InfPickStation();
            const auto& types = InfStationTypes(); const auto& all = catalog::All();
            if (g_infStationType >= 0) if (void* ic = Icon(all[g_infStationType].id)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(26, 26)); FlowSameLine(); }
            ImGui::SetNextItemWidth(FitW(260));
            if (ImGui::BeginCombo(NL(T("станция")), g_infStationType >= 0 ? all[g_infStationType].name.c_str() : "-")) {
                for (int t : types) {
                    if (!InfStationSuits(t)) continue;
                    ImGui::PushID(t);
                    if (void* ic = Icon(all[t].id)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(24, 24)); FlowSameLine(); }
                    if (ImGui::Selectable(all[t].name.c_str(), t == g_infStationType, 0, ImVec2(0, 24))) { g_infStationType = t; g_infRoute.clear(); }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
        }
    }
    if (g_infNet == 1) {
        ImGui::SetNextItemWidth(std::min(140.0f, ImGui::GetContentRegionAvail().x * 0.45f));
        if (ImGui::InputFloat(NL(T("минимальный радиус поворота, м")), &g_infRailMinR, 10, 25, "%.0f")) { g_infRailMinR = std::clamp(g_infRailMinR, 40.0f, 400.0f); g_infRoute.clear(); SettingsSave(); }
        ImGui::SetItemTooltip("%s", T("Составы длиннее автомобилей: радиус поворота оси пути не меньше этого. У дороги радиус задаёт режим."));
    }
    if (ImGui::Checkbox(T("примыкать к своей сети у концов"), &g_infJoin)) g_infRoute.clear();
    ImGui::Checkbox(T("развязки на пересечениях"), &g_infAutoIc);
    ImGui::SetItemTooltip("%s", T("Где трасса пересекает сама себя — клеверный лист (средний, если не помещается — малый или ромб): более поздний участок идёт по мосту. С параллельным путём обе дороги двойные. Где прямой участок трассы пересекает построенную дорогу — ромб, трасса над дорогой по мосту."));
    if (ImGui::Checkbox(T("параллельный путь"), &g_infParallel)) { g_infRoute.clear(); SettingsSave(); }
    if (g_infParallel) { FlowSameLine(CheckW(T("встречное направление"))); if (ImGui::Checkbox(T("встречное направление"), &g_infOpposite)) SettingsSave(); }
    if (g_infParallel) ImGui::SetItemTooltip("%s", T("Параллельная линия строится от дальнего конца: для односторонних дорог и путей движение по ней идёт навстречу основной."));
    if (g_infParallel) {
        ImGui::Indent(); ImGui::SetNextItemWidth(std::min(140.0f, ImGui::GetContentRegionAvail().x * 0.45f));
        if (g_infNet == 1) {   // a railway has its own distance (6 m at least, the user's wish)
            if (ImGui::InputFloat(NL(T("расстояние между осями, м")), &g_infRailParDist, 0.5f, 1, "%.1f")) { g_infRailParDist = std::clamp(g_infRailParDist, kInfRailParallelMin, 100.0f); g_infRoute.clear(); SettingsSave(); }
        } else if (ImGui::InputFloat(NL(T("расстояние между осями, м")), &g_infParallelDist, 1, 5, "%.0f")) { g_infParallelDist = std::clamp(g_infParallelDist, g_infMidRail ? 18.0f : kInfParallelMin, 200.0f); g_infRoute.clear(); SettingsSave(); }
        if (g_infNet == 1) ImGui::SetItemTooltip("%s", T("Для ж/д: между осями путей не меньше 6 м.")); else ImGui::SetItemTooltip("%s", T("Игра принимает дороги в 12 м друг от друга; с ж/д между полосами нужно от 18 м."));
        if (ImGui::Checkbox(T("общая площадка под обе линии"), &g_infUnifiedBed)) { g_infRoute.clear(); SettingsSave(); }
        ImGui::SetItemTooltip("%s", T("Земля выравнивается сразу под обе линии, как под одну широкую дорогу: одна высота. Выключено — каждая идёт по своей высоте."));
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
        for (int k = 0; k < 5; ++k) { if (ImGui::Selectable(T(kInfModes[k].name), k == g_infMode)) { g_infMode = k; g_infRoute.clear(); } ImGui::SetItemTooltip("%s", T(kInfModes[k].tip)); }
        ImGui::EndCombo();
    }
    ImGui::TextWrapped("%s", T(kInfModes[g_infMode].tip));
    if (g_infMode == 4) {
        float& g = g_infNet == 1 ? g_infShortRailGrade : g_infShortGrade;
        ImGui::SetNextItemWidth(FitW(220));
        if (ImGui::SliderFloat(NL(T("уклон до, %")), &g, g_infNet == 1 ? 3.5f : 5.0f, g_infNet == 1 ? 5.0f : 15.0f, "%.1f")) g_infRoute.clear();
        ImGui::SetNextItemWidth(FitW(220));
        if (ImGui::SliderFloat(NL(T("выемки и насыпи до, м")), &g_infShortCut, 8, 40, "%.0f")) g_infRoute.clear();
    }
    {   // the route's choices kept between games (user 2026-12-04: a wooden bridge chosen - the settings file had none of it)
        static int last = -1; const int h = g_infKind * 7919 + g_infBridgeKind * 104729 + g_infMode * 31 + g_infTunnelKind * 131 + (int)g_infOneWay * 3 + g_infOneWayKind * 5 + (int)g_infBridgeOn * 11 + (int)g_infTunnelOn * 13 + (int)g_infJoin * 17 + (int)(g_infShortGrade * 10) * 37 + (int)(g_infShortRailGrade * 10) * 41 + (int)g_infShortCut * 43 + g_infRailKind * 47 + g_infRailBridge * 53;
        if (last >= 0 && h != last) SettingsSave();
        last = h; }
    ImGui::Text(T("Точек: %d"), (int)g_infPts.size());
    ImGui::BeginDisabled(g_infPts.size() < 2);
    if (ImGui::Button(T("Проложить путь"))) InfMakeRoute();
    FlowSameLine(BtnW(T("Другой вариант"), false));
    if (ImGui::Button(T("Другой вариант"))) { g_infSeed = g_infSeed * 1103515245u + 12345u; InfMakeRoute(); }
    if (g_infSearch) { ImGui::TextUnformatted(T("Ищу путь…")); FlowSameLine(BtnW(T("Отмена"), false)); ImGui::PushID("route"); if (ImGui::Button(T("Отмена"))) InfCancel(); ImGui::PopID(); }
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
    {   std::wstring fl = GameDir() + L"DistrictPlanner.signal";         // test: "x z dx dz chain" - one rail signal (world)
        if (FILE* f = _wfopen(fl.c_str(), L"r")) {
            eng::InstantJob j; j.kind = 22; int ch = 0; const int n = fscanf(f, "%f %f %f %f %d", &j.a.x, &j.a.z, &j.b.x, &j.b.z, &ch); fclose(f); DeleteFileW(fl.c_str());
            if (n == 5 && !eng::InstantBusy()) { j.arg = ch; eng::QueueInstant({ j }); }
        }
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
                g_infMode = std::clamp(mode % 10, 0, 4); g_infNet = mode >= 10 ? 1 : 0; /* mode + 10 = rail */ g_infSeed = seed; g_infPts.clear(); g_infOpen = true;
                const bool absPts = mode >= 100;                  // mode + 100: the points are world coordinates (replaying a user's route)
                if (absPts) { g_infMode = std::clamp(mode % 10, 0, 4); g_infNet = (mode % 100) >= 10 ? 1 : 0; }
                for (size_t k = 0; k + 1 < v.size(); k += 2) { V3 p{ (absPts ? 0 : c.x) + v[k], 0, (absPts ? 0 : c.z) + v[k + 1] }; p.y = eng::TerrainHeight(p.x, p.z); g_infPts.push_back(p); }
                SettingsLoad();                                   // test: the parallel / smoothing choices from the file
                if (g_infStationsCfg >= 0) g_infStations = g_infStationsCfg != 0;
                InfMakeRoute(true); RouteDump("planned");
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
    fprintf(f, "infShortGrade %.1f\ninfShortRailGrade %.1f\ninfShortCut %.0f\n", g_infShortGrade, g_infShortRailGrade, g_infShortCut);
    fprintf(f, "infRailKind %d\ninfRailBridge %d\ninfSignals %d\ninfBlock %.0f\n", g_infRailKind, g_infRailBridge, (int)g_infSignals, g_infBlock);
}
static bool InfSettingsRead(const std::string& key, float v) { if (key == "tfArrows") { g_tfArrows = v != 0; return true; }
    if (key == "infKind2") { g_infKind2 = std::clamp((int)v, -1, (int)INF_N(kInfRoads) - 1); return true; }
    if (key == "infMidRail") { g_infMidRail = v != 0; return true; }
    const int i = (int)v;
    if (key == "infKind") g_infKind = std::clamp(i, 0, (int)INF_N(kInfRoads) - 1);
    else if (key == "infBridgeKind") g_infBridgeKind = std::clamp(i, 0, (int)INF_N(kInfBridgeKinds) - 1);
    else if (key == "infMode") g_infMode = std::clamp(i, 0, 4);
    else if (key == "infRailKind") g_infRailKind = std::clamp(i, 0, (int)INF_N(kInfRails) - 1);
    else if (key == "infRailBridge") g_infRailBridge = std::clamp(i, 0, 3);
    else if (key == "infSignals") g_infSignals = i != 0;
    else if (key == "infBlock") g_infBlock = std::clamp(v, 200.0f, 1000.0f);
    else if (key == "infShortGrade") g_infShortGrade = std::clamp(v, 5.0f, 15.0f);
    else if (key == "infShortRailGrade") g_infShortRailGrade = std::clamp(v, 3.5f, 5.0f);
    else if (key == "infShortCut") g_infShortCut = std::clamp(v, 8.0f, 40.0f);
    else if (key == "infTunnelKind") g_infTunnelKind = std::clamp(i, 0, (int)INF_N(kInfRoadTunnels) - 1);
    else if (key == "infOneWay") g_infOneWay = i != 0;
    else if (key == "infOneWayKind") g_infOneWayKind = std::clamp(i, 0, 1);
    else if (key == "infBridgeOn") g_infBridgeOn = i != 0;
    else if (key == "infTunnelOn") g_infTunnelOn = i != 0;
    else if (key == "infJoin") g_infJoin = i != 0;
    else return false;
    return true;
}

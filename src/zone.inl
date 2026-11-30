// Zone statistics (user, 2026-11-29): outline a zone and see what it takes to finish everything in it - resources and
// money in both currencies, work - and what the buildings there need and give: workers at a chosen load and shift
// factor, consumption and output, now and at that load, and what is missing. Read from the game (engine ZoneScan):
// construction stages per resource (delivered / needed), workers now / needed; prices from the resource objects.
// Included from ui.cpp after parks.inl.

bool g_pickZone = false, g_zoneSelectTab = false, g_zoneOpen = false;   // own window and toolbar button (user: not a planner tab)
struct ZoneArea { bool ok = false; std::vector<V3> pts; };
static ZoneArea g_zone;
static int g_zoneLoad = 95;             // load of the workplaces, %
static float g_zoneShift = 3.1f;        // people per workplace for round-the-clock work (user: "shift 3.1")
static std::vector<eng::ZoneBld> g_zoneB; static DWORD g_zoneT = 0;
static std::vector<std::vector<V3>> g_zoneRoads, g_zonePaths;   // game roads / footpaths with a point in the zone (drawn on the map)
struct ZoneFoot { V3 c[4]; ImU32 fill, line; };
static std::vector<ZoneFoot> g_zoneFoot;      // footprints of the buildings in the zone, corners on the ground
static std::vector<std::pair<std::string, std::array<float, 4>>> g_zonePrices; static bool g_zoneLogDue = false;

void SetZoneArea(const std::vector<V3>& pts) { g_zone.ok = true; g_zone.pts = pts; g_zoneT = 0; }

static bool ZoneInside(const V3& p) {
    const auto& q = g_zone.pts; bool in = false;
    for (size_t i = 0, j = q.size() - 1; i < q.size(); j = i++)
        if ((q[i].z > p.z) != (q[j].z > p.z) && p.x < (q[j].x - q[i].x) * (p.z - q[i].z) / (q[j].z - q[i].z) + q[i].x) in = !in;
    return in;
}
static const char* ResName(const std::string& id) {
    static const std::pair<const char*, const char*> k[] = {
        { "workers", "работа, чел.-дней" }, { "gravel", "гравий" }, { "steel", "сталь" }, { "bricks", "кирпич" }, { "boards", "доски" },
        { "concrete", "бетон" }, { "asphalt", "асфальт" }, { "prefabpanels", "панели" }, { "mcomponents", "мех. компоненты" },
        { "ecomponents", "эл. компоненты" }, { "wood", "дерево" }, { "cement", "цемент" }, { "aluminium", "алюминий" }, { "plastics", "пластик" },
        { "eletronics", "электроника" }, { "food", "продукты" }, { "clothes", "одежда" }, { "meat", "мясо" }, { "alcohol", "алкоголь" },
        { "fuel", "топливо" }, { "oil", "нефть" }, { "coal", "уголь" }, { "iron", "железо" }, { "chemicals", "химикаты" }, { "fabric", "ткань" },
        { "bitumen", "битум" }, { "plants", "урожай" }, { "livestock", "скот" }, { "water", "вода" }, { "eletric", "электричество" }, { "heat", "тепло" } };
    for (auto& e : k) if (id == e.first) return T(e.second);
    return id.c_str();
}

// Utilities and supplies of the zone once everything in it works (user, 2026-11-29: "no power, water, heat of the
// buildings, no food, water, trash and sewage of the zone"). Construction sites count as finished buildings. Loads are
// the game's own formulas (catalog, docs/mechanics.md 4.4, 52 of 52 checked in game); the nodes standing in the zone are
// compared with them. What residents eat and throw away is not found in the game's files or code yet: per-resident
// norms are estimates the player can change (saved with the other settings).
float g_zoneNorm[6] = { 0.65f, 0.25f, 0.10f, 0.20f, 0.03f, 0.50f };   // kg per resident a day: food meat clothes alcohol electronics trash
static void ZoneSupply(const std::vector<BuildingType>& cat, const std::map<std::string, int>& byId) {
    int people = 0, jobs = 0, unknown = 0;
    float mw = 0, mwNight = 0, heat = 0, water = 0, sewage = 0;
    float capMw = 0, capHeat = 0; int nSub = 0, nTrafo = 0, nHeat = 0, nWater = 0, nSewage = 0, nTrash = 0;
    for (auto& b : g_zoneB) {
        auto it = byId.find(b.id); if (it == byId.end()) { ++unknown; continue; }
        const BuildingType& t = cat[it->second];
        if (t.category == "LIVING") people += t.capacity;
        jobs += t.workers + t.profs;
        mw += t.powerLoad; mwNight += t.powerNight; heat += t.heatLoad; water += t.waterLoad; sewage += t.sewageLoad;
        if (t.category == "SUBSTATION") { ++nSub; capMw += t.powerCap; }
        else if (t.category == "TRANSFORMATOR") ++nTrafo;
        else if (t.heatCap > 0) { ++nHeat; capHeat += t.heatCap; }
        else if (t.category == "WATER_ENDSTATION") ++nWater;
        else if (t.category == "SEWAGE_ENDSTATION") ++nSewage;
        else if (t.category.find("TRASH") != std::string::npos || t.id.find("trash") != std::string::npos) ++nTrash;
    }
    {   static DWORD lastLog = 0;
        if (GetTickCount() - lastLog > 10000) { lastLog = GetTickCount();
            Log("zone supply: %d residents, %d jobs, power %.2f MW (night %.2f), substations %d (%.1f MW), heat %.0f (nodes %d, %.0f), water %.1f (nodes %d), sewage %.1f (nodes %d), trash containers %d, food %.2f t/day",
                people, jobs, mw, mwNight, nSub, capMw, heat, nHeat, capHeat, water, nWater, sewage, nSewage, nTrash, people * g_zoneNorm[0] / 1000.0f); } }
    ImGui::SeparatorText(T("Сети и снабжение (когда всё достроено)"));
    ImGui::Text(T("Жителей: %d, рабочих мест: %d"), people, jobs);
    if (ImGui::BeginTable("##zsup", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(T("что")); ImGui::TableSetupColumn(T("нужно")); ImGui::TableSetupColumn(T("узлы в зоне"));
        ImGui::TableHeadersRow();
        auto row = [](const char* what, const char* need, const char* nodes, bool bad) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(what);
            ImGui::TableNextColumn(); ImGui::TextUnformatted(need);
            ImGui::TableNextColumn(); if (bad) ImGui::TextColored(ImVec4(0.75f, 0.15f, 0.1f, 1), "%s", nodes); else ImGui::TextUnformatted(nodes);
        };
        char a[96], c[160];
        snprintf(a, sizeof(a), T("%.2f МВт днём, %.2f ночью"), mw, mwNight);
        int needSub = (int)std::ceil(mw / 2.5f - 1e-4f);
        snprintf(c, sizeof(c), T("подстанций %d (%.1f МВт), нужно %d; трансформаторов %d"), nSub, capMw, needSub, nTrafo);
        row(T("электричество"), a, c, capMw + 1e-4f < mw);
        int needHeat = (int)std::ceil(heat / 1000.0f - 1e-4f);
        snprintf(a, sizeof(a), T("%.0f ед. (тепловой пункт = 1000)"), heat);
        snprintf(c, sizeof(c), T("тепловых пунктов %d (%.0f), нужно %d"), nHeat, capHeat, needHeat);
        row(T("тепло"), a, c, capHeat + 1e-3f < heat);
        snprintf(a, sizeof(a), T("%.1f м³"), water); snprintf(c, sizeof(c), T("водоразборных узлов %d"), nWater);
        row(T("вода"), a, c, water > 0 && nWater == 0);
        snprintf(a, sizeof(a), T("%.1f м³"), sewage); snprintf(c, sizeof(c), T("резервуаров стоков %d"), nSewage);
        row(T("канализация"), a, c, sewage > 0 && nSewage == 0);
        static const char* nn[6] = { "продукты", "мясо", "одежда", "алкоголь", "электроника", "мусор" };
        for (int i = 0; i < 6; ++i) {
            snprintf(a, sizeof(a), T("%.2f т в день"), people * g_zoneNorm[i] / 1000.0f);
            if (i == 5) snprintf(c, sizeof(c), T("контейнеров %d (радиус 125 м)"), nTrash); else c[0] = 0;
            row(T(nn[i]), a, c, i == 5 && people > 0 && nTrash == 0);
        }
        ImGui::EndTable();
    }
    ImGui::TextDisabled("%s", T("Электричество, тепло, вода и канализация — по формулам игры (ёмкость зданий: вода и стоки = жители × 0,045). Еда, товары и мусор — оценка по нормам на жителя, поправьте их ниже."));
    if (unknown) ImGui::TextDisabled(T("Зданий без данных в каталоге мода: %d"), unknown);
    if (ImGui::TreeNode(T("Нормы на жителя, кг в день"))) {
        static const char* nn[6] = { "продукты", "мясо", "одежда", "алкоголь", "электроника", "мусор" };
        for (int i = 0; i < 6; ++i) {
            ImGui::SetNextItemWidth(FitW(120));
            if (ImGui::InputFloat(T(nn[i]), &g_zoneNorm[i], 0.01f, 0.1f, "%.2f")) { g_zoneNorm[i] = std::clamp(g_zoneNorm[i], 0.0f, 10.0f); SettingsSave(); }
        }
        ImGui::TreePop();
    }
}

void ZonePanel() {
    ImGui::TextWrapped("%s", T("Обведите зону: мод покажет, сколько нужно ресурсов, работы и денег, чтобы достроить всё в ней, и сколько зданиям нужно работников, что они потребляют и выпускают."));
    ImGui::BeginDisabled(!eng::Ready());
    const char* names[3] = { T("Прямоугольник"), T("Многоугольник"), T("Кисть") };
    for (int t = 0; t < 3; ++t) {
        if (t) FlowSameLine(118 + 4);
        bool active = g_pick && g_pickZone && g_drawTool == t;
        if (ImGui::Button(active ? T("Отмена") : names[t], ImVec2(118, 0))) { g_pick = !active; g_pickZone = !active; g_pickPark = g_pickInd = false; g_drawTool = t; g_draft.clear(); g_brushCells.clear(); }
    }
    if (g_drawTool == 2 && g_pickZone) {
        ImGui::SetNextItemWidth(FitW(160)); ImGui::SliderFloat(NL(T("радиус кисти, м")), &g_brushR, 10, 300, "%.0f");
        if (g_pick && !g_brushCells.empty()) { FlowSameLine(BtnW(T("Готово"), true)); if (ImGui::SmallButton(T("Готово"))) FinishBrush(); }
    }
    ImGui::EndDisabled();
    ImGui::SetNextItemWidth(FitW(160)); ImGui::SliderInt(NL(T("загрузка рабочих мест, %")), &g_zoneLoad, 10, 100);
    ImGui::SetNextItemWidth(FitW(160)); ImGui::InputFloat(NL(T("людей на место (смены, круглосуточно)")), &g_zoneShift, 0.1f, 0.5f, "%.1f");
    g_zoneShift = std::clamp(g_zoneShift, 1.0f, 6.0f);
    if (!g_zone.ok) { ImGui::TextDisabled("%s", T("Зона не выбрана.")); return; }
    if (GetTickCount() - g_zoneT > 3000) {                   // refreshed every 3 s while the tab is open
        g_zoneT = GetTickCount();
        std::vector<eng::ZoneBld> all; eng::ZoneScan(all);
        g_zoneB.clear(); for (auto& b : all) if (ZoneInside(b.pos)) g_zoneB.push_back(b);
        {   // what stands there, drawn on the map like a plan in reverse (user, 2026-11-30)
            std::vector<std::vector<V3>> L;
            eng::ListNetLines(0xf7a0, L); g_zoneRoads.clear();
            for (auto& l : L) for (auto& p : l) if (ZoneInside(p)) { g_zoneRoads.push_back(l); break; }
            g_zonePaths.clear();
            for (int mo : { 0xf968, 0xf7a8, 0xf908, 0xf8b0 }) { eng::ListNetLines(mo, L); for (auto& l : L) for (auto& p : l) if (ZoneInside(p)) { g_zonePaths.push_back(l); break; } }
            for (auto* set : { &g_zoneRoads, &g_zonePaths }) for (auto& l : *set) for (auto& p : l) p.y += 0.5f;
            g_zoneFoot.clear();
            const auto& cat = catalog::All();
            static std::map<std::string, int> byId;
            if (byId.empty()) for (size_t i = 0; i < cat.size(); ++i) byId[cat[i].id] = (int)i;
            for (auto& b : g_zoneB) {
                auto it = byId.find(b.id); if (it == byId.end()) continue;
                const BuildingType& t = cat[it->second];
                if (!(t.sx > 0 && t.sx < 500 && t.sz > 0 && t.sz < 500) || !(b.yaw == b.yaw)) continue;
                ZoneFoot f; float c = cosf(b.yaw), sn = sinf(b.yaw);
                const float cx[4] = { -0.5f, 0.5f, 0.5f, -0.5f }, cz[4] = { -0.5f, -0.5f, 0.5f, 0.5f };
                for (int k = 0; k < 4; ++k) {
                    float mx = cx[k] * t.sx, mz = cz[k] * t.sz;
                    f.c[k] = { b.pos.x + mx * c + mz * sn, 0, b.pos.z - mx * sn + mz * c };
                    f.c[k].y = eng::TerrainHeight(f.c[k].x, f.c[k].z) + 0.5f;
                }
                f.fill = b.site ? IM_COL32(240, 120, 30, 90) : CategoryColor(t.category, 90);
                f.line = b.site ? IM_COL32(240, 120, 30, 230) : IM_COL32(30, 30, 30, 200);
                g_zoneFoot.push_back(f);
            }
        }
        eng::ResourcePrices(g_zonePrices);
        g_zoneLogDue = true;
    }
    const auto& cat = catalog::All();
    std::map<std::string, int> byId; for (size_t i = 0; i < cat.size(); ++i) byId[cat[i].id] = (int)i;
    int sites = 0, wNow = 0, wNeed = 0;
    std::map<std::string, std::pair<float, float>> left;      // resource -> (still needed, total) on unfinished sites
    std::map<std::string, std::array<float, 3>> flow;         // resource -> consumption at load, output at load, output now
    for (auto& b : g_zoneB) {
        if (b.site) {
            ++sites;
            for (auto& c : b.cost) {
                // "workers" (work) is never counted as delivered in the stage records: all of it is left on a site
                float rest = c.res == "workers" ? c.need : std::max(0.0f, c.need - c.have);
                left[c.res].first += rest; left[c.res].second += c.need;
            }
            continue;
        }
        wNow += b.wNow; wNeed += b.wNeed;
        auto it = byId.find(b.id); if (it == byId.end()) continue;
        const BuildingType& t = cat[it->second];
        float atLoad = b.wNeed * g_zoneLoad / 100.0f;
        for (auto& p : t.prod) { flow[p.first][1] += p.second * atLoad; flow[p.first][2] += p.second * b.wNow; }
        for (auto& p : t.cons) flow[p.first][0] += p.second * atLoad;
    }
    ImGui::Separator();
    ImGui::Text(T("Зданий в зоне: %d, из них стройплощадок: %d"), (int)g_zoneB.size(), sites);
    // jobs of the zone as they are now, apart from the shift calculation below (user, 2026-11-30)
    ImGui::TextColored(ImVec4(0.1f, 0.35f, 0.6f, 1), T("Рабочих мест в зоне: %d  ·  занято сейчас: %d  ·  свободно: %d"), wNeed, wNow, std::max(0, wNeed - wNow));
    // ---- to finish
    ImGui::SeparatorText(T("Чтобы достроить"));
    if (left.empty()) ImGui::TextDisabled("%s", T("Недостроенного в зоне нет."));
    else {
        double money[2] = { 0, 0 }; float haveAll = 0, needAll = 0;
        if (ImGui::BeginTable("##zleft", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn(T("ресурс")); ImGui::TableSetupColumn(T("осталось")); ImGui::TableSetupColumn(T("всего")); ImGui::TableSetupColumn(T("купить остаток ₽ / $"));
            ImGui::TableHeadersRow();
            for (auto& l : left) {
                if (l.second.second <= 0.001f) continue;
                if (l.first != "workers") { haveAll += l.second.second - l.second.first; needAll += l.second.second; }
                float pr[2] = { 0, 0 };
                for (auto& p : g_zonePrices) if (p.first == l.first) { pr[0] = p.second[2]; pr[1] = p.second[0]; }
                money[0] += pr[0] * l.second.first; money[1] += pr[1] * l.second.first;
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::TextUnformatted(ResName(l.first));
                ImGui::TableNextColumn(); ImGui::Text("%.1f", l.second.first);
                ImGui::TableNextColumn(); ImGui::Text("%.1f", l.second.second);
                ImGui::TableNextColumn(); if (pr[0] > 0 || pr[1] > 0) ImGui::Text("%.0f / %.0f", pr[0] * l.second.first, pr[1] * l.second.first); else ImGui::TextDisabled("—");
            }
            ImGui::EndTable();
        }
        if (needAll > 0) ImGui::Text(T("Материалы завезены на %.0f %%"), 100.0f * haveAll / needAll);
        ImGui::Text(T("Купить недостающее: %.0f ₽ или %.0f $ (без работы)"), money[0], money[1]);
        ImGui::SetItemTooltip("%s", T("Цены — закупочные из игры (меняются со временем). Какая из двух колонок цен игры — рубли, а какая — доллары, сверено не с окном торговли, а по коду; работа (чел.-дни) в деньги не пересчитана."));
    }
    if (g_zoneLogDue) {
        g_zoneLogDue = false; std::string l;
        for (auto& x : left) { char b[64]; snprintf(b, sizeof(b), " %s %.1f/%.1f", x.first.c_str(), x.second.first, x.second.second); l += b; }
        std::string fl; for (auto& x : flow) { char b[80]; snprintf(b, sizeof(b), " %s -%.1f +%.1f", x.first.c_str(), x.second[0], x.second[1]); fl += b; }
        Log("zone: %d buildings, %d sites, workers %d/%d, prices %d; left:%s; flow:%s", (int)g_zoneB.size(), sites, wNow, wNeed, (int)g_zonePrices.size(), l.c_str(), fl.c_str());
    }
    // ---- workers
    ImGui::SeparatorText(T("Работники"));
    float atLoad = wNeed * g_zoneLoad / 100.0f;
    ImGui::Text(T("Рабочих мест: %d, работают сейчас: %d, не хватает: %d"), wNeed, wNow, std::max(0, wNeed - wNow));
    ImGui::Text(T("При загрузке %d %%: %.0f работников, людей с учётом смен (×%.1f): %.0f"), g_zoneLoad, atLoad, g_zoneShift, atLoad * g_zoneShift);
    ZoneSupply(cat, byId);
    // ---- flows
    ImGui::SeparatorText(T("Потребление и выпуск в день"));
    if (flow.empty()) ImGui::TextDisabled("%s", T("Производств в зоне нет."));
    else if (ImGui::BeginTable("##zflow", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(T("ресурс")); ImGui::TableSetupColumn(T("потребление")); ImGui::TableSetupColumn(T("выпуск")); ImGui::TableSetupColumn(T("выпуск сейчас"));
        ImGui::TableHeadersRow();
        for (auto& f : flow) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(ResName(f.first));
            ImGui::TableNextColumn(); if (f.second[0] > 0) ImGui::Text("%.2f", f.second[0]); else ImGui::TextDisabled("—");
            ImGui::TableNextColumn(); if (f.second[1] > 0) ImGui::Text("%.2f", f.second[1]); else ImGui::TextDisabled("—");
            ImGui::TableNextColumn(); if (f.second[1] > 0) ImGui::Text("%.2f", f.second[2]); else ImGui::TextDisabled("—");
        }
        ImGui::EndTable();
        ImGui::TextDisabled("%s", T("Выпуск и потребление — по нормам зданий из файлов игры (на работника в день при полной работе); «сейчас» — по числу работающих."));
    }
}

void DrawZone() {
    {   // test: DistrictPlanner.zonetest "x z half" - a square zone, the panel opens on this tab
        std::wstring zf = GameDir() + L"DistrictPlanner.zonetest";
        if (FILE* f = _wfopen(zf.c_str(), L"r")) {
            float x = 0, z = 0, h = 200; int got = fscanf(f, "%f %f %f", &x, &z, &h); fclose(f); DeleteFileW(zf.c_str());
            if (got >= 2) { SetZoneArea({ { x - h, 0, z - h }, { x + h, 0, z - h }, { x + h, 0, z + h }, { x - h, 0, z + h } }); g_zoneOpen = true; Log("zone test: %.0f %.0f +-%.0f", x, z, h); }
        }
    }
    if (!g_zone.ok || !g_zoneOpen) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    auto o = g_zone.pts; if (!o.empty()) o.push_back(o[0]);
    for (auto& q : o) q.y = eng::TerrainHeight(q.x, q.z) + 0.5f;
    DrawPolyline(dl, o, IM_COL32(230, 180, 40, 220), 2.5f);
    // drawn cheaply and safely (a whole-map zone crashed in the video driver): heights and corners come from the
    // refresh, only what is on screen is drawn, at most ~6000 lines and 2000 footprints a frame
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    auto onScreen = [&](const ImVec2& a) { return a.x == a.x && a.y == a.y && a.x > -ds.x && a.x < 2 * ds.x && a.y > -ds.y && a.y < 2 * ds.y; };
    int budget = 6000;
    auto lines = [&](const std::vector<std::vector<V3>>& set, ImU32 col, float th) {
        for (auto& l : set) {
            ImVec2 prev; bool have = false;
            for (auto& p : l) {
                ImVec2 sp; bool ok = Proj(p, sp) && onScreen(sp);
                if (ok && have && budget-- > 0) dl->AddLine(prev, sp, col, th);
                prev = sp; have = ok;
            }
            if (budget <= 0) return;
        }
    };
    lines(g_zoneRoads, IM_COL32(70, 70, 78, 220), 5.0f);
    lines(g_zonePaths, IM_COL32(235, 235, 235, 220), 2.0f);
    int nb = 0;
    for (auto& f : g_zoneFoot) {
        if (nb >= 2000) break;
        ImVec2 g[4]; bool ok = true;
        for (int k = 0; k < 4 && ok; ++k) ok = Proj(f.c[k], g[k]) && onScreen(g[k]);
        if (!ok) continue;
        ++nb;
        dl->AddQuadFilled(g[0], g[1], g[2], g[3], f.fill);
        dl->AddQuad(g[0], g[1], g[2], g[3], f.line, 1.5f);
    }
}

void ZoneWindow() {
    ImGui::SetNextWindowSize(ImVec2(560, 640), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(760, 110), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(T("Зона##dp_zone"), &g_zoneOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; } WrapText();
    ZonePanel();
    ImGui::End();
}

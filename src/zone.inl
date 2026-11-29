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
    for (auto& b : g_zoneB) { ImVec2 sp; V3 p = b.pos; p.y += 2; if (Proj(p, sp)) dl->AddCircleFilled(sp, 4, b.site ? IM_COL32(240, 120, 30, 230) : IM_COL32(80, 160, 230, 200)); }
}

void ZoneWindow() {
    ImGui::SetNextWindowSize(ImVec2(560, 640), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(760, 110), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(T("Зона##dp_zone"), &g_zoneOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; } WrapText();
    ZonePanel();
    ImGui::End();
}

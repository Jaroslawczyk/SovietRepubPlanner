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
// Map layers of the zone (user, 2026-11-30: "the zone must show what really stands in the game"): bits of g_zoneLayers
enum { ZL_BLD, ZL_NAMES, ZL_CONN, ZL_ROAD, ZL_PATH, ZL_RAIL, ZL_CONV, ZL_PIPE, ZL_HEAT, ZL_WIRE, ZL_OTHER, ZL_TREE, ZL_N };
int g_zoneLayers = (1 << ZL_N) - 1;
struct ZoneNet { int mgr; int layer; ImU32 col; float th; };   // th: band width on the ground, m
static const ZoneNet kZoneNets[] = {      // network managers in G (docs/internals.md), drawn in their own colours
    { 0xf7a0, ZL_ROAD, IM_COL32(255, 140, 30, 175), 12.0f }, { 0xf968, ZL_PATH, IM_COL32(110, 235, 110, 170), 2.5f },
    { 0xf908, ZL_RAIL, IM_COL32(70, 45, 30, 190), 4.0f },   { 0xf800, ZL_CONV, IM_COL32(170, 90, 220, 190), 2.0f },
    { 0xfaf0, ZL_PIPE, IM_COL32(60, 130, 255, 200), 1.2f }, { 0xfa98, ZL_HEAT, IM_COL32(230, 50, 40, 200), 1.2f },
    { 0xfa20, ZL_WIRE, IM_COL32(250, 220, 40, 210), 0.8f }, { 0xfa18, ZL_WIRE, IM_COL32(250, 240, 120, 210), 1.0f },
    { 0xf7a8, ZL_OTHER, IM_COL32(160, 160, 160, 160), 0.6f }, { 0xf8b0, ZL_OTHER, IM_COL32(160, 160, 160, 160), 1.0f },
    { 0xf858, ZL_OTHER, IM_COL32(160, 160, 160, 160), 1.0f }, { 0xf9c0, ZL_OTHER, IM_COL32(160, 160, 160, 160), 1.0f } };
static const int kZoneNetN = sizeof(kZoneNets) / sizeof(kZoneNets[0]);
static std::vector<std::vector<V3>> g_zoneNet[kZoneNetN];   // pieces with a point in the zone (ends at their nodes)
static std::vector<float> g_zoneNetW[kZoneNetN];              // drawn width of each (roads by their kind)
float RoadDrawW(int type);
static std::vector<eng::NetNode> g_zoneNode[kZoneNetN];     // nodes in the zone: junctions (3+), dead ends (1)
static std::vector<V3> g_zoneTrees; static DWORD g_zoneTreeT = 0;   // trees / bushes in the zone (3 m cells), layer ZL_TREE
struct ZoneFoot { V3 c[4]; V3 mid; ImU32 fill; bool site; const char* name; };
static std::vector<ZoneFoot> g_zoneFoot;      // footprints of the buildings in the zone, corners on the ground
static std::vector<eng::ZoneConn> g_zoneConn; // connection points of those buildings (world)
static float g_zoneFit[4] = {}; static int g_zoneFitN = 0;   // connection fit of the 4 model -> world variants (this refresh)
static int ZoneFitBest() {    // variant with the smallest error once enough buildings were compared, else the plain one
    if (g_zoneFitN < 3) return 0;
    int b = 0; for (int v = 1; v < 4; ++v) if (g_zoneFit[v] < g_zoneFit[b]) b = v;
    return b;
}
static std::vector<ImU32> g_zonePipeCol;      // per pipe piece: water blue, sewage brown, unknown grey-blue

// A connection marker like the game's: road entry grey hexagon, pedestrian blue circle, conveyor in / out purple
// triangles, water blue, sewage brown, heating red, wire yellow, rail dark. Filled = attached, hollow with a red dot =
// free. Unknown kinds: grey dot with the kind number.
static void ZoneMarker(ImDrawList* dl, ImVec2 s, int kind, bool att, float r) {
    ImU32 col; int shape = 0;     // 0 circle, 1 hexagon, 2 triangle up, 3 triangle down, 4 square
    switch (kind) {
    case 0: col = IM_COL32(140, 140, 150, 255); shape = 1; break;
    case 2: col = IM_COL32(50, 130, 255, 255); break;
    case 6: col = IM_COL32(170, 90, 220, 255); shape = 3; break;
    case 7: col = IM_COL32(170, 90, 220, 255); shape = 2; break;
    case 8: col = IM_COL32(250, 220, 40, 255); shape = 4; break;
    case 11: case 12: col = IM_COL32(230, 50, 40, 255); shape = 4; break;
    case 19: col = IM_COL32(40, 110, 230, 255); shape = 4; break;
    case 20: col = IM_COL32(130, 85, 45, 255); shape = 4; break;
    case 1: case 3: col = IM_COL32(60, 40, 30, 255); shape = 4; break;
    default: col = IM_COL32(150, 150, 150, 255); break;
    }
    auto poly = [&](bool fill) {
        ImU32 c = fill ? col : col; float th = 3.0f;
        if (shape == 0) { if (fill) dl->AddCircleFilled(s, r, c, 16); else dl->AddCircle(s, r, c, 16, th); }
        else if (shape == 1) { if (fill) dl->AddNgonFilled(s, r * 1.15f, c, 6); else dl->AddNgon(s, r * 1.15f, c, 6, th); }
        else if (shape == 4) { ImVec2 a(s.x - r * 0.85f, s.y - r * 0.85f), b(s.x + r * 0.85f, s.y + r * 0.85f); if (fill) dl->AddRectFilled(a, b, c); else dl->AddRect(a, b, c, 0, 0, th); }
        else { float d = shape == 2 ? -1.0f : 1.0f;
            ImVec2 p1(s.x, s.y + d * r * 1.2f), p2(s.x - r * 1.1f, s.y - d * r * 0.7f), p3(s.x + r * 1.1f, s.y - d * r * 0.7f);
            if (fill) dl->AddTriangleFilled(p1, p2, p3, c); else dl->AddTriangle(p1, p2, p3, c, th); }
    };
    if (att) { poly(true); if (shape == 1) dl->AddText(ImVec2(s.x - 4, s.y - 7), IM_COL32(255, 255, 255, 255), ">"); }
    else {   // free: a red cross like a dead end (user 2026-12-04: "mark the unconnected points of the houses with crosses too")
        dl->AddCircleFilled(s, r * 1.2f, IM_COL32(255, 255, 255, 170), 16); poly(false);
        const float k = r * 0.8f;
        dl->AddLine(ImVec2(s.x - k, s.y - k), ImVec2(s.x + k, s.y + k), IM_COL32(220, 20, 20, 255), 3.5f);
        dl->AddLine(ImVec2(s.x - k, s.y + k), ImVec2(s.x + k, s.y - k), IM_COL32(220, 20, 20, 255), 3.5f); }
    if (col == IM_COL32(150, 150, 150, 255) && kind != 2) { char t[8]; snprintf(t, sizeof(t), "%d", kind); dl->AddText(ImVec2(s.x + r, s.y - r), IM_COL32(255, 255, 255, 255), t); }
}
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
struct ZoneTotals { int sites = 0, capAll = 0, capReady = 0, jobsReady = 0, jobsAll = 0, wNow = 0, unknown = 0, live = 0, liveAll = 0; };
static ZoneTotals g_zoneTot;
static void ZoneSupply(const ZoneTotals& Z) {
    const auto& cat = catalog::All();
    static std::map<std::string, int> byId; if (byId.empty()) for (size_t i = 0; i < cat.size(); ++i) byId[cat[i].id] = (int)i;
    int people = Z.capAll, jobs = Z.jobsAll, unknown = Z.unknown;
    float mw = 0, mwNight = 0, heat = 0, water = 0, sewage = 0;
    float capMw = 0, capHeat = 0; int nSub = 0, nTrafo = 0, nHeat = 0, nWater = 0, nSewage = 0, nTrash = 0;
    for (auto& b : g_zoneB) {
        auto it = byId.find(b.id); if (it == byId.end()) continue;
        const BuildingType& t = cat[it->second];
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
    ImGui::Text(T("Мест в жилье: %d, рабочих мест: %d (как выше, «когда всё достроено»)"), people, jobs);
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
    // reset (user 2026-12-04: "the zone card has no reset button"): the drawn zone and everything counted for it
    FlowSameLine(BtnW(T("Сбросить"), false));
    ImGui::BeginDisabled(!g_zone.ok && g_draft.empty() && g_brushCells.empty());
    if (ImGui::Button(T("Сбросить"))) { g_zone.ok = false; g_zone.pts.clear(); g_draft.clear(); g_brushCells.clear(); if (g_pickZone) { g_pick = false; g_pickZone = false; } }
    ImGui::EndDisabled();
    if (g_drawTool == 2 && g_pickZone) {
        ImGui::SetNextItemWidth(FitW(160)); ImGui::SliderFloat(NL(T("радиус кисти, м")), &g_brushR, 10, 300, "%.0f");
        if (g_pick && !g_brushCells.empty()) { FlowSameLine(BtnW(T("Готово"), true)); if (ImGui::SmallButton(T("Готово"))) FinishBrush(); }
    }
    ImGui::EndDisabled();
    ImGui::SetNextItemWidth(FitW(160)); ImGui::SliderInt(NL(T("загрузка рабочих мест, %")), &g_zoneLoad, 10, 100);
    ImGui::SetNextItemWidth(FitW(160)); ImGui::InputFloat(NL(T("людей на место (смены, круглосуточно)")), &g_zoneShift, 0.1f, 0.5f, "%.1f");
    g_zoneShift = std::clamp(g_zoneShift, 1.0f, 6.0f);
    if (ImGui::TreeNode(T("Слои карты и легенда"))) {
        static const char* nm[ZL_N] = { "здания", "названия", "входы и подключения", "дороги", "дорожки", "ж/д", "конвейеры", "вода / канализация", "отопление", "провода", "прочие сети", "деревья / кусты" };
        static const ImU32 sw[ZL_N] = { IM_COL32(90, 160, 255, 255), IM_COL32(255, 255, 255, 255), IM_COL32(50, 130, 255, 255), IM_COL32(255, 140, 30, 255),
            IM_COL32(110, 235, 110, 255), IM_COL32(70, 45, 30, 255), IM_COL32(170, 90, 220, 255), IM_COL32(60, 130, 255, 255), IM_COL32(230, 50, 40, 255),
            IM_COL32(250, 220, 40, 255), IM_COL32(160, 160, 160, 255), IM_COL32(20, 110, 35, 255) };
        for (int i = 0; i < ZL_N; ++i) {
            if (i % 2) FlowSameLine(200);
            ImVec2 p = ImGui::GetCursorScreenPos(); float h = ImGui::GetFrameHeight();
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + h * 0.25f), ImVec2(p.x + 10, p.y + h * 0.75f), sw[i]);
            ImGui::Dummy(ImVec2(14, h)); ImGui::SameLine(0, 2);
            bool on = g_zoneLayers >> i & 1;
            ImGui::PushID(i);
            if (ImGui::Checkbox(T(nm[i]), &on)) { g_zoneLayers = on ? g_zoneLayers | (1 << i) : g_zoneLayers & ~(1 << i); SettingsSave(); }
            ImGui::PopID();
        }
        static const std::pair<const char*, ImU32> bc[] = {
            { "жильё", IM_COL32(90, 160, 255, 255) }, { "магазины", IM_COL32(255, 170, 40, 255) }, { "школы, сады", IM_COL32(120, 220, 120, 255) },
            { "медицина", IM_COL32(240, 80, 80, 255) }, { "культура", IM_COL32(200, 110, 230, 255) }, { "спорт", IM_COL32(60, 200, 190, 255) },
            { "склады", IM_COL32(150, 120, 90, 255) }, { "транспорт", IM_COL32(205, 205, 210, 255) }, { "электростанции", IM_COL32(250, 220, 40, 255) },
            { "нефть, топливо", IM_COL32(35, 35, 35, 255) }, { "уголь", IM_COL32(85, 85, 90, 255) }, { "руда, металл", IM_COL32(120, 140, 165, 255) },
            { "лес, доски", IM_COL32(140, 90, 40, 255) }, { "еда, сельхоз", IM_COL32(70, 170, 60, 255) }, { "химия, пластик", IM_COL32(150, 70, 190, 255) },
            { "стройматериалы", IM_COL32(215, 190, 130, 255) }, { "электроника", IM_COL32(40, 190, 190, 255) }, { "ткани, одежда", IM_COL32(240, 130, 180, 255) } };
        for (size_t i = 0; i < sizeof(bc) / sizeof(bc[0]); ++i) {
            if (i % 3) FlowSameLine(140);
            ImVec2 p = ImGui::GetCursorScreenPos(); float h = ImGui::GetTextLineHeight();
            ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + h, p.y + h), bc[i].second);
            ImGui::Dummy(ImVec2(h + 2, h)); ImGui::SameLine(0, 2); ImGui::TextUnformatted(T(bc[i].first));
        }
        ImGui::SetNextItemWidth(FitW(140));
        if (ImGui::SliderFloat(NL(T("ширина дорог с тротуарами, м")), &g_drawRoadW, 6, 20, "%.1f")) SettingsSave();
        ImGui::TextDisabled("%s", T("Стройплощадка — оранжевая штриховая обводка. Подключение: залитое — присоединено, полое с красной точкой — свободно. Въезд — серый шестиугольник, вход — синий круг, конвейер — фиолетовые треугольники, вода/канализация/отопление/провод — квадраты своего цвета."));
        ImGui::TreePop();
    }
    if (!g_zone.ok) { ImGui::TextDisabled("%s", T("Зона не выбрана.")); return; }
    if (GetTickCount() - g_zoneT > 3000) {                   // refreshed every 3 s while the tab is open
        g_zoneT = GetTickCount();
        {   // trees: asked of the forest every 10 s (counted on the render thread), kept inside the zone
            std::vector<V3> tr;
            if (eng::TakeTreeScan(tr)) { g_zoneTrees.clear(); for (auto& t : tr) if (ZoneInside(t)) { t.y = eng::TerrainHeight(t.x, t.z) + 0.3f; g_zoneTrees.push_back(t); } }
            if ((g_zoneLayers & (1 << ZL_TREE)) && GetTickCount() - g_zoneTreeT > 10000) {
                g_zoneTreeT = GetTickCount(); V3 mn{ 1e9f, 0, 1e9f }, mx{ -1e9f, 0, -1e9f };
                for (auto& p : g_zone.pts) { mn.x = std::min(mn.x, p.x); mn.z = std::min(mn.z, p.z); mx.x = std::max(mx.x, p.x); mx.z = std::max(mx.z, p.z); }
                if (!g_zone.pts.empty() && (mx.x - mn.x) * (mx.z - mn.z) < 4e6f) eng::RequestTreeScan(mn, mx);   // up to 2 x 2 km
            }
        }
        std::vector<eng::ZoneBld> all; eng::ZoneScan(all);
        g_zoneB.clear(); for (auto& b : all) if (ZoneInside(b.pos)) g_zoneB.push_back(b);
        {   // what stands there, drawn on the map like a plan in reverse (user, 2026-11-30)
            std::vector<std::vector<V3>> L; std::string netLog;
            for (int k = 0; k < kZoneNetN; ++k) {
                std::vector<eng::NetPiece> P; std::vector<eng::NetNode> N;
                eng::ListNetPieces(kZoneNets[k].mgr, P, N); g_zoneNet[k].clear(); g_zoneNode[k].clear(); g_zoneNetW[k].clear();
                for (auto& pc : P) for (auto& p : pc.pts) if (ZoneInside(p)) {
                    g_zoneNet[k].push_back(pc.pts); g_zoneNetW[k].push_back(kZoneNets[k].mgr == 0xf7a0 ? RoadDrawW(pc.type) : kZoneNets[k].th); break; }
                if (kZoneNets[k].mgr == 0xf7a0) { std::map<int, int> byT; for (auto& pc : P) for (auto& p : pc.pts) if (ZoneInside(p)) { ++byT[pc.type]; break; }
                    std::string t; for (auto& [ty, c] : byT) { char q[48]; snprintf(q, sizeof(q), " kind %d: %d (%.1f m)", ty, c, RoadDrawW(ty)); t += q; } static std::string lastT; if (t != lastT) { lastT = t; Log("zone roads by kind:%s", t.c_str()); } }
                for (auto& n : N) if (ZoneInside(n.p)) { n.p.y = eng::TerrainHeight(n.p.x, n.p.z) + 0.3f; g_zoneNode[k].push_back(n); }
                for (auto& l : g_zoneNet[k]) for (auto& p : l) p.y = eng::TerrainHeight(p.x, p.z) + 0.3f;
                char b[40]; snprintf(b, sizeof(b), " %x:%d", kZoneNets[k].mgr, (int)g_zoneNet[k].size()); netLog += b;
            }
            g_zoneFoot.clear(); g_zoneConn.clear();
            const auto& cat = catalog::All();
            static std::map<std::string, int> byId;
            if (byId.empty()) for (size_t i = 0; i < cat.size(); ++i) byId[cat[i].id] = (int)i;
            std::map<int, int> unknownKinds; int nAtt = 0;
            // which model -> world transform the game uses: the catalog's connection points (model) are put through 4
            // variants (z sign, yaw sign) and compared with the game's own connection points (world, +0xa10)
            for (auto& x : g_zoneFit) x = 0; g_zoneFitN = 0;
            for (auto& b : g_zoneB) {
                auto it = byId.find(b.id); if (it == byId.end() || b.conns.empty() || !(b.yaw == b.yaw)) continue;
                const BuildingType& t = cat[it->second]; if (t.conns.empty()) continue;
                for (int v = 0; v < 4; ++v) {
                    float zs = ((v & 1) ? -1.0f : 1.0f) * (b.mirror ? -1.0f : 1.0f), y = (v & 2) ? -b.yaw : b.yaw;
                    float cc = cosf(y), ss = sinf(y), err = 0;
                    for (auto& cn : t.conns) {
                        float mx = cn.x, mzz = cn.z * zs;
                        V3 w{ b.pos.x + mx * cc + mzz * ss, 0, b.pos.z - mx * ss + mzz * cc };
                        float best = 1e9f; for (auto& gc : b.conns) best = std::min(best, hypotf(gc.p.x - w.x, gc.p.z - w.z));
                        err += std::min(best, 30.0f);
                    }
                    g_zoneFit[v] += err / t.conns.size();
                }
                ++g_zoneFitN;
            }
            const int fv = ZoneFitBest();
            for (auto& b : g_zoneB) {
                for (auto& c : b.conns) {
                    g_zoneConn.push_back(c); nAtt += c.att;
                    static const int known[] = { 0, 1, 2, 3, 6, 7, 8, 11, 12, 19, 20 };
                    if (std::find(std::begin(known), std::end(known), c.kind) == std::end(known)) unknownKinds[c.kind]++;
                }
                auto it = byId.find(b.id); if (it == byId.end()) continue;
                const BuildingType& t = cat[it->second];
                if (!(t.sx > 0 && t.sx < 500 && t.sz > 0 && t.sz < 500) || !(b.yaw == b.yaw)) continue;
                // the model's box: centre (cx, cz) is rarely the model origin; a mirrored model (MIRRORZ_) has z negated
                float yawU = (fv & 2) ? -b.yaw : b.yaw;
                ZoneFoot f; float c = cosf(yawU), sn = sinf(yawU), mz = (b.mirror ? -1.0f : 1.0f) * ((fv & 1) ? -1.0f : 1.0f);
                const float cx[4] = { -0.5f, 0.5f, 0.5f, -0.5f }, cz[4] = { -0.5f, -0.5f, 0.5f, 0.5f };
                for (int k = 0; k < 5; ++k) {
                    float mx = k < 4 ? t.cx + cx[k] * t.sx : t.cx, mzz = (k < 4 ? t.cz + cz[k] * t.sz : t.cz) * mz;
                    V3 w{ b.pos.x + mx * c + mzz * sn, 0, b.pos.z - mx * sn + mzz * c };
                    w.y = eng::TerrainHeight(w.x, w.z) + 0.5f;
                    (k < 4 ? f.c[k] : f.mid) = w;
                }
                f.site = b.site; f.fill = BuildingColor(t, 110); f.name = t.name.c_str();
                g_zoneFoot.push_back(f);
            }
            {   // water or sewage: no field in the pipe piece tells them apart (DistrictPlanner.piecedump, 2026-11-30), so a
                // pipe takes the kind of the building connection at its end (19 water, 20 sewage), passed along pieces
                // that share an end
                const auto& P = g_zoneNet[4]; size_t n = P.size();
                std::vector<int> par(n), kind(n, 0);
                for (size_t i = 0; i < n; ++i) par[i] = (int)i;
                std::function<int(int)> F = [&](int i) { return par[i] == i ? i : par[i] = F(par[i]); };
                auto near2 = [](const V3& a, const V3& b, float d) { return fabsf(a.x - b.x) < d && fabsf(a.z - b.z) < d; };
                for (size_t i = 0; i < n; ++i) for (size_t j = i + 1; j < n; ++j) {
                    if (P[i].empty() || P[j].empty()) continue;
                    const V3* ei[2] = { &P[i].front(), &P[i].back() }; const V3* ej[2] = { &P[j].front(), &P[j].back() };
                    for (auto a : ei) for (auto b : ej) if (near2(*a, *b, 0.5f)) par[F((int)i)] = F((int)j);
                }
                for (size_t i = 0; i < n; ++i) if (!P[i].empty())
                    for (auto& c : g_zoneConn) if ((c.kind == 19 || c.kind == 20) && (near2(c.p, P[i].front(), 2.5f) || near2(c.p, P[i].back(), 2.5f))) kind[F((int)i)] = c.kind;
                g_zonePipeCol.assign(n, IM_COL32(120, 150, 200, 200));
                int nw = 0, ns = 0;
                for (size_t i = 0; i < n; ++i) { int k = kind[F((int)i)]; if (k == 19) { g_zonePipeCol[i] = IM_COL32(40, 120, 255, 235); ++nw; } else if (k == 20) { g_zonePipeCol[i] = IM_COL32(150, 90, 40, 235); ++ns; } }
                char b[64]; snprintf(b, sizeof(b), "; pipes water %d sewage %d unknown %d", nw, ns, (int)n - nw - ns); netLog += b;
            }
            {   float n = (float)std::max(1, g_zoneFitN); char b[200];
                snprintf(b, sizeof(b), "; transform fit over %d buildings, mean conn error m: plain %.2f, -z %.2f, -yaw %.2f, -z-yaw %.2f -> variant %d",
                    g_zoneFitN, g_zoneFit[0] / n, g_zoneFit[1] / n, g_zoneFit[2] / n, g_zoneFit[3] / n, fv); netLog += b; }
            std::string uk; for (auto& u : unknownKinds) { char x[24]; snprintf(x, sizeof(x), " %d(x%d)", u.first, u.second); uk += x; }
            static std::string lastLog;
            char head[160]; snprintf(head, sizeof(head), "zone overlay: %d buildings, %d connections (%d attached), net pieces:", (int)g_zoneFoot.size(), (int)g_zoneConn.size(), nAtt);
            std::string line = head + netLog + (uk.empty() ? std::string() : "; unknown connection kinds:" + uk);
            if (line != lastLog) { lastLog = line; Log("%s", line.c_str()); }
        }
        eng::ResourcePrices(g_zonePrices);
        g_zoneLogDue = true;
    }
    const auto& cat = catalog::All();
    std::map<std::string, int> byId; for (size_t i = 0; i < cat.size(); ++i) byId[cat[i].id] = (int)i;
    // One set of numbers for the whole window (user, 2026-11-30: the top said 0 jobs, the supply table 85; 150 residents
    // against 1045): "now" = finished buildings as the game reports them, "when finished" = the same plus the sites with
    // their catalog values. The load / shift calculation and the supply table use "when finished".
    ZoneTotals& Z = g_zoneTot; Z = ZoneTotals();
    std::map<std::string, std::pair<float, float>> left;      // resource -> (still needed, total) on unfinished sites
    std::map<std::string, std::array<float, 3>> flow;         // resource -> consumption at load, output at load, output now
    for (auto& b : g_zoneB) {
        auto it = byId.find(b.id);
        const BuildingType* t = it == byId.end() ? nullptr : &cat[it->second];
        if (!t) ++Z.unknown;
        int cap = t && t->category == "LIVING" ? t->capacity : 0;
        Z.capAll += cap;
        if (b.site) {
            ++Z.sites;
            int jobs = t ? t->workers + t->profs : 0; Z.jobsAll += jobs;
            for (auto& c : b.cost) {
                // "workers" (work) is never counted as delivered in the stage records: all of it is left on a site
                float rest = c.res == "workers" ? c.need : std::max(0.0f, c.need - c.have);
                left[c.res].first += rest; left[c.res].second += c.need;
            }
            if (t) { float atLoad = jobs * g_zoneLoad / 100.0f;
                for (auto& p : t->prod) flow[p.first][1] += p.second * atLoad;
                for (auto& p : t->cons) flow[p.first][0] += p.second * atLoad; }
            continue;
        }
        Z.capReady += cap; if (cap > 0) { Z.live += b.live; Z.liveAll += b.liveAll; }
        Z.wNow += b.wNow; Z.jobsReady += b.wNeed; Z.jobsAll += b.wNeed;
        if (!t) continue;
        float atLoad = b.wNeed * g_zoneLoad / 100.0f;
        for (auto& p : t->prod) { flow[p.first][1] += p.second * atLoad; flow[p.first][2] += p.second * b.wNow; }
        for (auto& p : t->cons) flow[p.first][0] += p.second * atLoad;
    }
    const int sites = Z.sites, wNow = Z.wNow;
    ImGui::Separator();
    ImGui::Text(T("Зданий в зоне: %d, из них стройплощадок: %d"), (int)g_zoneB.size(), sites);
    ImGui::TextColored(ImVec4(0.1f, 0.35f, 0.6f, 1), T("Жильё: %d мест, из них в готовых домах %d, на стройках %d"), Z.capAll, Z.capReady, Z.capAll - Z.capReady);
    ImGui::TextColored(ImVec4(0.1f, 0.35f, 0.6f, 1), T("Живёт сейчас: %d взрослых (с детьми %d), свободно мест в готовых домах %d"), Z.live, Z.liveAll, std::max(0, Z.capReady - Z.live));
    ImGui::TextColored(ImVec4(0.1f, 0.35f, 0.6f, 1), T("Рабочих мест: сейчас %d (занято %d)  ·  когда всё достроено %d"), Z.jobsReady, wNow, Z.jobsAll);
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
        Log("zone: %d buildings, %d sites, housing %d (ready %d, living now %d), jobs now %d taken %d, when finished %d, prices %d; left:%s; flow:%s", (int)g_zoneB.size(), sites,
            Z.capAll, Z.capReady, Z.live, Z.jobsReady, wNow, Z.jobsAll, (int)g_zonePrices.size(), l.c_str(), fl.c_str());
    }
    // ---- workers
    ImGui::SeparatorText(T("Работники"));
    if (ImGui::BeginTable("##zjobs", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(""); ImGui::TableSetupColumn(T("сейчас (готовые)")); ImGui::TableSetupColumn(T("когда всё достроено"));
        ImGui::TableHeadersRow();
        auto row = [](const char* what, int a, int b) { ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextUnformatted(what);
            ImGui::TableNextColumn(); ImGui::Text("%d", a); ImGui::TableNextColumn(); ImGui::Text("%d", b); };
        row(T("рабочих мест"), Z.jobsReady, Z.jobsAll);
        row(T("занято"), wNow, wNow);
        row(T("свободно"), std::max(0, Z.jobsReady - wNow), std::max(0, Z.jobsAll - wNow));
        ImGui::EndTable();
    }
    float atLoad = Z.jobsAll * g_zoneLoad / 100.0f;
    ImGui::Text(T("Когда всё достроено, при загрузке %d %%: %.0f работников, людей с учётом смен (×%.1f): %.0f"), g_zoneLoad, atLoad, g_zoneShift, atLoad * g_zoneShift);
    ZoneSupply(Z);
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
    {   // test: DistrictPlanner.zonetest "x z half" - a square zone, the panel opens on this tab; empty = around the view centre
        std::wstring zf = GameDir() + L"DistrictPlanner.zonetest";
        if (FILE* f = _wfopen(zf.c_str(), L"r")) {
            float x = 0, z = 0, h = 200; int got = fscanf(f, "%f %f %f", &x, &z, &h); fclose(f); DeleteFileW(zf.c_str());
            if (got < 2) { V3 la; if (eng::LookAtNow(la)) { x = la.x; z = la.z; got = 2; } }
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
    int budget = 20000;
    // a network piece as a band of its width on the ground (user, 2026-11-30: "a thin thread, not as wide as the road"),
    // a disc at every point so bends, junctions and the ends at the nodes have no gaps
    auto line1 = [&](const std::vector<V3>& l, ImU32 col, float w) { DrawBand(dl, l, w, col, &budget); };
    auto lines = [&](const std::vector<std::vector<V3>>& set, ImU32 col, float th) { for (auto& l : set) { if (budget <= 0) return; line1(l, col, th); } };
    for (int k = 0; k < kZoneNetN; ++k) if (g_zoneLayers >> kZoneNets[k].layer & 1) {
        if (kZoneNets[k].mgr == 0xfaf0 && g_zonePipeCol.size() == g_zoneNet[k].size()) {
            for (size_t i = 0; i < g_zoneNet[k].size(); ++i) line1(g_zoneNet[k][i], g_zonePipeCol[i], kZoneNets[k].th);
        } else for (size_t i = 0; i < g_zoneNet[k].size() && budget > 0; ++i)
            line1(g_zoneNet[k][i], kZoneNets[k].col, i < g_zoneNetW[k].size() ? g_zoneNetW[k][i] : kZoneNets[k].th);
        // roads and footpaths: junctions (3 pieces or more) ringed white, dead ends (1 piece, nothing attached) red
        if (k <= 1) for (auto& n : g_zoneNode[k]) {
            if (n.deg == 2) continue;
            ImVec2 sp; if (!Proj(n.p, sp) || !onScreen(sp)) continue;
            bool dead = n.deg == 1;
            if (dead) for (auto& c : g_zoneConn) if (fabsf(c.p.x - n.p.x) < 4.0f && fabsf(c.p.z - n.p.z) < 4.0f) { dead = false; break; }
            // a footpath end on a road (the game joins it there) is not a dead end either
            if (dead && k == 1) for (auto& l : g_zoneNet[0]) { for (auto& q : l) if (fabsf(q.x - n.p.x) < 6 && fabsf(q.z - n.p.z) < 6) { dead = false; break; } if (!dead) break; }
            // bigger marks, readable from afar (user, 2026-11-30)
            if (n.deg >= 3) dl->AddCircle(sp, 8, IM_COL32(255, 255, 255, 240), 16, 2.5f);
            else if (dead) {
                dl->AddCircleFilled(sp, 12, IM_COL32(255, 255, 255, 170), 16);
                dl->AddLine(ImVec2(sp.x - 9, sp.y - 9), ImVec2(sp.x + 9, sp.y + 9), IM_COL32(220, 20, 20, 255), 3.5f);
                dl->AddLine(ImVec2(sp.x - 9, sp.y + 9), ImVec2(sp.x + 9, sp.y - 9), IM_COL32(220, 20, 20, 255), 3.5f);
            }
        }
    }
    int nb = 0;
    if (g_zoneLayers & (1 << ZL_TREE)) for (auto& t : g_zoneTrees) {   // crowns like the park preview
        if (budget-- <= 0) break;
        V3 e{ t.x + 2.5f, t.y, t.z }; ImVec2 sp, se; if (!Proj(t, sp) || !Proj(e, se) || !onScreen(sp)) continue;
        float r = std::max(2.5f, hypotf(se.x - sp.x, se.y - sp.y));
        dl->AddCircleFilled(sp, r, IM_COL32(20, 110, 35, 200), 10); dl->AddCircle(sp, r, IM_COL32(200, 240, 190, 160), 10, 1.0f);
    }
    if (g_zoneLayers & (1 << ZL_BLD)) for (auto& f : g_zoneFoot) {
        if (nb >= 2000) break;
        ImVec2 g[4]; bool ok = true;
        for (int k = 0; k < 4 && ok; ++k) ok = Proj(f.c[k], g[k]) && onScreen(g[k]);
        if (!ok) continue;
        ++nb;
        dl->AddQuadFilled(g[0], g[1], g[2], g[3], f.fill);
        if (f.site) {           // construction site: the same colour, orange dashed outline
            for (int k = 0; k < 4; ++k) {
                ImVec2 a = g[k], b = g[(k + 1) % 4]; float len = hypotf(b.x - a.x, b.y - a.y); int n = std::max(1, (int)(len / 8));
                for (int q = 0; q < n; q += 2) {
                    float t0 = (float)q / n, t1 = std::min(1.0f, (float)(q + 1) / n);
                    dl->AddLine(ImVec2(a.x + (b.x - a.x) * t0, a.y + (b.y - a.y) * t0), ImVec2(a.x + (b.x - a.x) * t1, a.y + (b.y - a.y) * t1), IM_COL32(255, 130, 20, 255), 2.0f);
                }
            }
        } else dl->AddQuad(g[0], g[1], g[2], g[3], IM_COL32(25, 25, 25, 210), 1.5f);
        if (g_zoneLayers & (1 << ZL_NAMES)) {
            ImVec2 m; ImVec2 ts = ImGui::CalcTextSize(f.name);
            float minX = std::min(std::min(g[0].x, g[1].x), std::min(g[2].x, g[3].x)), maxX = std::max(std::max(g[0].x, g[1].x), std::max(g[2].x, g[3].x));
            if (ts.x < maxX - minX && Proj(f.mid, m)) {
                dl->AddText(ImVec2(m.x - ts.x / 2 + 1, m.y - ts.y / 2 + 1), IM_COL32(0, 0, 0, 220), f.name);
                dl->AddText(ImVec2(m.x - ts.x / 2, m.y - ts.y / 2), IM_COL32(255, 255, 255, 255), f.name);
            }
        }
    }
    if (g_zoneLayers & (1 << ZL_CONN)) {
        int nc = 0;
        for (auto& c : g_zoneConn) {
            if (nc >= 3000) break;
            ImVec2 sp; V3 p = c.p; p.y += 0.3f;
            if (!Proj(p, sp) || !onScreen(sp)) continue;
            ++nc;
            ZoneMarker(dl, sp, c.kind, c.att, 10.0f);
        }
    }
}

void ZoneWindow() {
    ImGui::SetNextWindowSize(ImVec2(560, 640), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(760, 110), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(T("Зона##dp_zone"), &g_zoneOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; } WrapText(); TitleVersion(false);
    ZonePanel();
    ImGui::End();
}

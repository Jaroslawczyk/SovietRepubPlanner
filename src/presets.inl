// Ready-made sets (user, 2026-11-29: "add ready districts to housing, ready parks, and in industry ready assemblies that
// are simply put down - fields, wheat and everything needed - and full complexes with warehouses, intermediate
// warehouses, conveyors and logistics; a separate tab in every window"). A set fixes every setting and the size of its
// plot; picked from the list, the plot follows the cursor (the slider turns it), a click puts it down and the mod
// builds it at once with the same machinery as a drawn plot.
// Included from ui.cpp after transport.inl.

struct HousePreset { const char* name; const char* tip; float w, h; int layout; const char* houses; int pop; bool ring, cross; };
static const HousePreset kHousePresets[] = {
    { "Деревня на 300 жителей", "Сельские дома вдоль улиц, магазин и остановка; участок ~260 × 200 м.", 260, 200, 1,
      "civ_dedinaru1,civ_dedinaru2,civ_dedinaru3,civ_dedina4a,civ_dedina5a", 300, true, false },
    { "Посёлок на 1000 жителей", "Кирпичные дома на 10–50 жителей вдоль улиц, улица по контуру; ~420 × 320 м.", 420, 320, 1,
      "residental_brick_1,residental_brick_2,residental_brick_6,residental_brick_7", 1000, true, false },
    { "Квартал хрущёвок на 3000", "Панельные дома серии 464 вокруг дворов, школа, детсад, магазин, кольцевая улица; ~420 × 360 м.", 420, 360, 2,
      "hrusevka", 3000, true, false },
    { "Микрорайон на 7000", "Панельные дома 464 и современные панельные, кольцевая и поперечная улицы; ~620 × 480 м.", 620, 480, 2,
      "hrusevka,panelak_moderny", 7000, true, true },
    { "Старый городской квартал на 2000", "Старые городские дома на 75–135 жителей вокруг дворов; ~380 × 300 м.", 380, 300, 2,
      "civ_mesto1,civ_mesto2,civ_mesto3,civ_mesto5", 2000, true, false },
};
struct ParkPreset { const char* name; float w, h; int style, density, decor, ring; unsigned seed; };
static const ParkPreset kParkPresets[] = {
    { "Сквер у дома (70 × 50 м)", 70, 50, 2, 60, 60, 0, 1 },
    { "Регулярный парк (200 × 150 м)", 200, 150, 0, 60, 50, 1, 1 },
    { "Пейзажный парк (240 × 180 м)", 240, 180, 1, 60, 40, 1, 2 },
    { "Бульвар (300 × 50 м)", 300, 50, 4, 70, 30, 0, 1 },
    { "Площадь с памятником (120 × 120 м)", 120, 120, 5, 40, 80, 0, 1 },
    { "Спортивный парк (220 × 150 м)", 220, 150, 6, 60, 30, 1, 1 },
    { "Парк отдыха (260 × 200 м)", 260, 200, 7, 60, 50, 2, 1 },
    { "Лесопарк (300 × 240 м)", 300, 240, 8, 80, 10, 1, 1 },
};
struct IndPreset { const char* name; const char* tip; const char* product; float perYear; };
static const IndPreset kIndPresets[] = {
    { "Поля: урожай 2000 т/год", "Поля и всё для них: склад урожая, гараж, узлы сетей.", "plants", 2000 },
    { "Пищевой комбинат 5000 т/год", "Поля, вода, пищевой завод, буферные склады, склад продуктов, конвейеры, подстанции с трансформатором.", "food", 5000 },
    { "Мясокомбинат 1500 т/год", "Скот, корм, мясокомбинат, склады, узлы сетей.", "meat", 1500 },
    { "Кирпичный завод 10 000 т/год", "Карьер, кирпичный завод, склад кирпича, конвейеры.", "bricks", 10000 },
    { "Бетонный узел 20 000 т/год", "Гравий, цемент, бетонный завод, склады.", "concrete", 20000 },
    { "Лесопилка: доски 8000 т/год", "Лес, лесопилка, склад досок.", "boards", 8000 },
    { "Металлургический комбинат 20 000 т/год", "Руда, уголь, металлургия, склады и ленты.", "steel", 20000 },
    { "Швейная фабрика 1000 т/год", "Ткань, швейная фабрика, склад одежды.", "clothes", 1000 },
};

struct Stamp { bool on = false; int kind = 0, idx = 0; float w = 200, h = 200; } g_stamp;   // kind 1 district, 2 park, 3 industry
float g_stampAngle = 0;          // degrees, turns the plot
bool  g_stampBuild = true;       // build right after it is put down
int   g_stampPending = 0;        // 1: the district plan is being made, build it when ready

static std::vector<V3> StampCorners(float cx, float cz) {
    float a = g_stampAngle * kPi / 180, c = cosf(a), s = sinf(a), hw = g_stamp.w / 2, hh = g_stamp.h / 2;
    std::vector<V3> out;
    const float k[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    for (auto& q : k) { float x = cx + q[0] * hw * c - q[1] * hh * s, z = cz + q[0] * hw * s + q[1] * hh * c; out.push_back({ x, eng::TerrainHeight(x, z), z }); }
    return out;
}

static void ApplyHousePreset(const HousePreset& p) {
    const auto& all = catalog::All();
    g_houseSel.assign(all.size(), 0);
    std::string ids = std::string(",") + p.houses + ",";
    int n = 0;
    for (size_t i = 0; i < all.size(); ++i) if (ids.find("," + all[i].id + ",") != std::string::npos) { g_houseSel[i] = 1; g_houseShare[i] = 50; ++n; }
    g_autoHouse = n == 0;            // none of them in this game: the mod picks
    g_population = p.pop; g_fillAll = false; g_layout = p.layout;
    g_ringRoad = p.ring; g_ringCorners = 0; g_crossRoad = p.cross; g_roadType = 1;
}
static void ApplyIndPreset(const IndPreset& p) {
    auto prods = IndProducts();
    for (size_t i = 0; i < prods.size(); ++i) if (prods[i] == p.product) g_indProduct = (int)i;
    g_indPerYear = p.perYear;
    g_indConv = true; g_indNodes = true; g_indStops = true; g_indStoreFinal = true;
    std::vector<ChainRow> rows;
    if (g_indProduct >= 0) IndChain(prods[g_indProduct], g_indPerYear / 365.0f, 0, prods, rows);
    for (auto& r : rows) if (r.depth > 0) { g_indStore[r.res] = true; g_indMode.erase(r.res); }   // intermediate warehouses, logistics auto
}
// plot for an industry set: the footprints of its chain with streets and gaps
static void IndPresetSize(float& w, float& h) {
    const auto& all = catalog::All();
    float A = 0, maxD = 30;
    for (int t : IndChainBuildings()) { A += (all[t].sx + 14) * (all[t].sz + 22); maxD = std::max(maxD, std::max(all[t].sx, all[t].sz)); }
    A *= 1.8f;
    w = std::clamp(sqrtf(A * 1.5f), maxD * 2 + 60, 1400.0f);
    h = std::clamp(A / w, maxD + 60, 1000.0f);
}

void StartStamp(int kind, int idx) {
    g_stamp.on = true; g_stamp.kind = kind; g_stamp.idx = idx;
    if (kind == 1) { g_stamp.w = kHousePresets[idx].w; g_stamp.h = kHousePresets[idx].h; }
    else if (kind == 2) { g_stamp.w = kParkPresets[idx].w; g_stamp.h = kParkPresets[idx].h; }
    else { ApplyIndPreset(kIndPresets[idx]); IndPresetSize(g_stamp.w, g_stamp.h); }
    g_pick = false; g_pickPark = g_pickInd = g_pickZone = false;
    Log("ready set: %d/%d picked, plot %.0f x %.0f m", kind, idx, g_stamp.w, g_stamp.h);
}

static void PlaceStamp(const std::vector<V3>& pts) {
    g_stamp.on = false;
    if (g_stamp.kind == 1) {
        ApplyHousePreset(kHousePresets[g_stamp.idx]);
        g_pickPark = g_pickInd = g_pickZone = false;
        SetArea(pts);
        g_open = true;
        g_stampPending = g_stampBuild ? 1 : 0;
        Log("ready district '%s' put down, plan follows%s", kHousePresets[g_stamp.idx].name, g_stampBuild ? ", then the build" : "");
    } else if (g_stamp.kind == 2) {
        const ParkPreset& p = kParkPresets[g_stamp.idx];
        g_parkStyle = p.style; g_parkStep = kParkStyles[p.style].step; g_parkDensity = p.density; g_parkDecor = p.decor;
        g_parkSeed = p.seed; g_parkRing = p.ring; g_parkTextMode = false;
        g_pickPark = true; SetArea(pts); g_parkOpen = true;
        if (g_stampBuild && g_park.ok && !g_park.paths.empty()) ParkBuild();
        Log("ready park '%s' put down%s", p.name, g_stampBuild ? " and queued" : "");
    } else {
        g_pickInd = true; SetArea(pts); g_indOpen = true;
        if (g_stampBuild && g_indZone.ok && !g_indZone.items.empty()) IndBuild();
        Log("ready complex '%s' put down: %d buildings%s", kIndPresets[g_stamp.idx].name, (int)g_indZone.items.size(), g_stampBuild ? ", queued" : "");
    }
}

// every frame: the plot under the cursor; left click puts it down, right click cancels
void StampTick() {
    if (g_stampPending == 1 && !g_planBusy && !g_dirty && g_area.ok && eng::Ready() && !eng::InstantBusy()) {
        g_stampPending = 0;
        if (!g_plan.buildings.empty()) { InstantStart(); Log("ready district: build started, %d buildings", (int)g_plan.buildings.size()); }
    }
    {   // test: DistrictPlanner.stamptest "kind idx [x z angle]" puts a ready set down without the mouse; without x z it
        // looks for the emptiest spot within 1.5 km of the view (no buildings, no lines over the plot) and goes there
        std::wstring f = GameDir() + L"DistrictPlanner.stamptest";
        if (eng::Ready()) if (FILE* fp = _wfopen(f.c_str(), L"r")) {
            int k = 0, i = 0; float x = 0, z = 0, a = 0; int got = fscanf(fp, "%d %d %f %f %f", &k, &i, &x, &z, &a); fclose(fp); DeleteFileW(f.c_str());
            if (got >= 2) {
                StartStamp(k, i); g_stampAngle = got >= 5 ? a : 0;
                if (got < 4) {
                    V3 c{}; ViewCentre(c);
                    std::vector<PathSeg> lines;
                    for (int mo : { 0xf7a0, 0xf968, 0xfa18, 0xfa20, 0xfa98, 0xfaf0 }) { std::vector<std::vector<V3>> M; eng::ListNetLines(mo, M);
                        for (auto& l : M) for (size_t q = 0; q + 1 < l.size(); ++q) lines.push_back({ l[q].x, l[q].z, l[q + 1].x, l[q + 1].z }); }
                    float best = 1e9f; x = c.x; z = c.z;
                    for (float rr = 0; rr <= 1500; rr += 150) for (int s = 0; s < (rr == 0 ? 1 : 12); ++s) {
                        float px = c.x + rr * cosf(s * kPi / 6), pz = c.z + rr * sinf(s * kPi / 6);
                        int bad = 0; float h0 = eng::TerrainHeight(px, pz), hmin = h0, hmax = h0;
                        for (float du = -g_stamp.w / 2 - 20; du <= g_stamp.w / 2 + 20; du += 20) for (float dv = -g_stamp.h / 2 - 20; dv <= g_stamp.h / 2 + 20; dv += 20) {
                            float qx = px + du, qz = pz + dv, h = eng::TerrainHeight(qx, qz);
                            hmin = std::min(hmin, h); hmax = std::max(hmax, h);
                            if (h < 1.0f) bad += 5;                               // water
                            if (eng::Occupied(qx, qz)) bad += 3;
                            for (auto& q : lines) if (SegDist(q, qx, qz) < 10) { ++bad; break; }
                        }
                        float score = bad * 10 + (hmax - hmin) + rr * 0.002f;
                        if (score < best) { best = score; x = px; z = pz; }
                    }
                    Log("ready set test: spot %.0f %.0f (score %.1f)", x, z, best);
                    ViewGoTo(x, z);
                }
                PlaceStamp(StampCorners(x, z));
            }
        }
    }
    if (!g_stamp.on || !eng::Ready()) return;
    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsMouseClicked(1) || ImGui::IsKeyPressed(ImGuiKey_Escape)) { g_stamp.on = false; return; }
    V3 hit;
    if (io.WantCaptureMouse || !eng::ScreenToTerrain(io.MousePos.x, io.MousePos.y, io.DisplaySize.x, io.DisplaySize.y, hit)) return;
    auto c = StampCorners(hit.x, hit.z);
    std::vector<V3> line;
    for (int e = 0; e < 4; ++e) for (int k = 0; k <= 12; ++k) {
        const V3& p = c[e]; const V3& q = c[(e + 1) % 4];
        V3 w{ p.x + (q.x - p.x) * k / 12, 0, p.z + (q.z - p.z) * k / 12 }; w.y = eng::TerrainHeight(w.x, w.z) + 0.4f; line.push_back(w);
    }
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    ImU32 col = g_stamp.kind == 1 ? IM_COL32(255, 235, 80, 255) : g_stamp.kind == 2 ? IM_COL32(120, 230, 120, 255) : IM_COL32(240, 150, 60, 255);
    DrawPolyline(dl, line, col, 3.0f);
    char b[160]; snprintf(b, sizeof(b), T("Клик — поставить (%.0f × %.0f м), ПКМ — отмена"), g_stamp.w, g_stamp.h);
    dl->AddText(ImVec2(io.MousePos.x + 18, io.MousePos.y + 10), IM_COL32(255, 255, 255, 255), b);
    if (ImGui::IsMouseClicked(0)) PlaceStamp(c);
}

// the list of one kind as cards: name, what is in it, a button that takes it to the cursor
static void StampCommon() {
    ImGui::SetNextItemWidth(FitW(200)); ImGui::SliderFloat(NL(T("поворот участка, °")), &g_stampAngle, 0, 180, "%.0f");
    FlowSameLine(BtnW("+90°", true)); if (ImGui::SmallButton("+90°")) g_stampAngle = fmodf(g_stampAngle + 90, 180);
    ImGui::Checkbox(T("строить сразу после установки"), &g_stampBuild);
    if (g_stamp.on) ImGui::TextColored(ImVec4(0.65f, 0.35f, 0.05f, 1), "%s", T("Участок следует за курсором: клик по карте ставит, ПКМ — отмена."));
}
void ReadyDistrictsUi() {
    ImGui::TextWrapped("%s", T("Готовые кварталы: выберите набор, наведите прямоугольник на карту и кликните — план строится и ставится в игру сразу."));
    StampCommon();
    for (int i = 0; i < (int)(sizeof(kHousePresets) / sizeof(kHousePresets[0])); ++i) {
        ImGui::PushID(i);
        ImGui::SeparatorText(T(kHousePresets[i].name));
        {   std::string first = kHousePresets[i].houses; first = first.substr(0, first.find(','));   // the game's picture of its first house
            if (void* ic = Icon(first)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(40, 40)); FlowSameLine(); } }
        ImGui::TextWrapped("%s", T(kHousePresets[i].tip));
        bool act = g_stamp.on && g_stamp.kind == 1 && g_stamp.idx == i;
        if (ImGui::Button(act ? T("Отмена") : T("Поставить на карту"), ImVec2(200, 0))) { if (act) g_stamp.on = false; else StartStamp(1, i); }
        ImGui::PopID();
    }
}
void ReadyParksUi() {
    ImGui::TextWrapped("%s", T("Готовые парки: выберите, наведите на карту и кликните — парк строится сразу (дорожки к улицам рядом проводятся сами)."));
    StampCommon();
    static const char* ringName[3] = { "", "дорожка по контуру", "улица по контуру" };
    for (int i = 0; i < (int)(sizeof(kParkPresets) / sizeof(kParkPresets[0])); ++i) {
        ImGui::PushID(i);
        const ParkPreset& p = kParkPresets[i];
        ImGui::SeparatorText(T(p.name));
        {   static const char* kSetIcon[] = { "fountain2", "tree_beech", "fountain3", "monument_statue_big", "tree_poplar", "monument_star", "playground_football", "co_ferris_wheel", "tree_pine" };
            if (void* ic = Icon(kSetIcon[p.style % 9])) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(40, 40)); FlowSameLine(); } }
        ImGui::TextWrapped("%s%s%s", T(kParkStyles[p.style].tip), p.ring ? " · " : "", p.ring ? T(ringName[p.ring]) : "");
        bool act = g_stamp.on && g_stamp.kind == 2 && g_stamp.idx == i;
        if (ImGui::Button(act ? T("Отмена") : T("Поставить на карту"), ImVec2(200, 0))) { if (act) g_stamp.on = false; else StartStamp(2, i); }
        ImGui::PopID();
    }
}
void ReadyIndustryUi() {
    ImGui::TextWrapped("%s", T("Готовые комплексы: вся цепочка с буферными складами, складом готовой продукции, конвейерами, гаражом, подстанциями с трансформатором и узлами воды и тепла. Выберите, наведите на карту и кликните."));
    StampCommon();
    for (int i = 0; i < (int)(sizeof(kIndPresets) / sizeof(kIndPresets[0])); ++i) {
        ImGui::PushID(i);
        ImGui::SeparatorText(T(kIndPresets[i].name));
        if (void* ic = ResIcon(kIndPresets[i].product)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(40, 40)); FlowSameLine(); }   // the product's picture
        ImGui::TextWrapped("%s", T(kIndPresets[i].tip));
        bool act = g_stamp.on && g_stamp.kind == 3 && g_stamp.idx == i;
        if (ImGui::Button(act ? T("Отмена") : T("Поставить на карту"), ImVec2(200, 0))) { if (act) g_stamp.on = false; else StartStamp(3, i); }
        if (act) { FlowSameLine(); ImGui::TextDisabled("%.0f × %.0f м", g_stamp.w, g_stamp.h); }
        ImGui::PopID();
    }
}

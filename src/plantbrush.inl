// Plants tab of the parks window (user, 2026-12-05): "a new tab Plants - brushes in ready shapes: plant in a strip
// and set the spacing yourself, along a perimeter as a square, a circle, a polygon, or over the area; pick which
// plant to put or several (then with percentages); nothing picked - chosen automatically".
// The zone comes from the window's own Rectangle / Polygon / Brush picking (SetParkArea hands it here while this tab
// is shown). Included from parks.inl.

bool  g_plTab = false;                       // the Plants tab is shown: a picked zone is for planting
std::vector<V3> g_plZone;                    // as picked (a polygon's points in drawing order)
int   g_plMode = 2;                          // 0 strip along the drawn line, 1 along the perimeter, 2 over the area
int   g_plShape = 0;                         // perimeter / area: 0 as drawn, 1 circle, 2 square
float g_plStep = 8;                          // spacing of the plants, m
int   g_plRows = 1;                          // strip / perimeter: rows side by side (spacing apart)
int   g_plJitter = 20;                       // area: random shift of each plant, % of the spacing
std::vector<std::pair<std::string, int>> g_plMix;   // picked plants and their shares (%); empty = automatic
std::vector<V3> g_plPts;                     // where the plants go (preview and build)
std::vector<std::string> g_plKinds;          // the plant for each point
std::string g_plNote;
int   g_plTool = 3;                          // how the zone was drawn: 0 line, 1 square, 2 circle, 3 polygon / rectangle, 4 brush
int   g_plDensity = 100;                     // planting density: the share of the spots that get a plant, %
extern int g_pickShape;

static void PlantsSetArea(const std::vector<V3>& pts) { g_plZone = pts; g_plShape = 0; }
static void PlantsBuild();

// the shape the plants follow: the zone as drawn, or the circle / square that fits into it
static std::vector<V3> PlShape(bool closed) {
    const auto& z = g_plZone; if (z.size() < 2) return z;
    if (g_plShape == 0 || g_plMode == 0 || z.size() < 3) return z;
    float cx = 0, cz = 0; for (auto& p : z) { cx += p.x; cz += p.z; } cx /= z.size(); cz /= z.size();
    float r = 1e9f; size_t best = 0; float bl = -1;           // the largest circle round the centroid inside the zone
    for (size_t i = 0; i < z.size(); ++i) {
        const V3 &a = z[i], &b = z[(i + 1) % z.size()]; float dx = b.x - a.x, dz = b.z - a.z, l2 = dx * dx + dz * dz;
        float t = l2 > 1e-6f ? std::clamp(((cx - a.x) * dx + (cz - a.z) * dz) / l2, 0.0f, 1.0f) : 0;
        r = std::min(r, hypotf(a.x + dx * t - cx, a.z + dz * t - cz));
        if (l2 > bl) { bl = l2; best = i; }
    }
    r = std::max(r, 3.0f); std::vector<V3> out;
    if (g_plShape == 1) { const int n = std::max(12, (int)(2 * 3.14159f * r / 3)); for (int k = 0; k < n; ++k) { float a = 2 * 3.14159f * k / n; out.push_back({ cx + cosf(a) * r, 0, cz + sinf(a) * r }); } }
    else {   // a square along the zone's longest side, as big as fits round the centroid
        const V3 &a = z[best], &b = z[(best + 1) % z.size()]; float l = std::max(0.01f, hypotf(b.x - a.x, b.z - a.z));
        const float ux = (b.x - a.x) / l, uz = (b.z - a.z) / l, vx = -uz, vz = ux, h = r * 0.7071f;   // half side: the corners on the circle
        for (int s : { 0, 1, 2, 3 }) { float su = (s == 0 || s == 3) ? -h : h, sv = s < 2 ? -h : h; out.push_back({ cx + ux * su + vx * sv, 0, cz + uz * su + vz * sv }); }
    }
    (void)closed; return out;
}

static bool PlInside(const std::vector<V3>& poly, float x, float z) {
    bool in = false; for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
        if (((poly[i].z > z) != (poly[j].z > z)) && (x < (poly[j].x - poly[i].x) * (z - poly[i].z) / (poly[j].z - poly[i].z) + poly[i].x)) in = !in;
    return in;
}

// the plant for the next point: by the shares picked, else a mix of the park's broadleaf and conifer trees
static std::string PlPick(unsigned& rnd) {
    rnd = rnd * 1664525u + 1013904223u; const int roll = (int)((rnd >> 8) % 100);
    if (!g_plMix.empty()) {
        int tot = 0; for (auto& m : g_plMix) tot += std::max(0, m.second);
        if (tot <= 0) return g_plMix[(rnd >> 4) % g_plMix.size()].first;
        int at = (int)((long long)roll * tot / 100), acc = 0;
        for (auto& m : g_plMix) { acc += std::max(0, m.second); if (at < acc) return m.first; }
        return g_plMix.back().first;
    }
    return kParkTrees[(rnd >> 4) % 5];   // (the park's broadleaf and conifer trees)
}

static void PlGenerate() {
    g_plPts.clear(); g_plKinds.clear();
    if (g_plZone.size() < 2) { g_plNote.clear(); return; }
    const float st = std::max(1.5f, g_plStep);
    std::vector<V3> pts;
    auto along = [&](const std::vector<V3>& line, bool closed, float off) {   // every st m along the line, off m to its left
        const size_t n = line.size(); if (n < 2) return; float carry = 0;
        for (size_t i = 0; i + (closed ? 0 : 1) < n; ++i) {
            const V3 &a = line[i], &b = line[(i + 1) % n]; float L = hypotf(b.x - a.x, b.z - a.z); if (L < 0.01f) continue;
            float ux = (b.x - a.x) / L, uz = (b.z - a.z) / L;
            for (float s = carry; s <= L; s += st) pts.push_back({ a.x + ux * s - uz * off, 0, a.z + uz * s + ux * off });
            carry = st - fmodf(L - carry, st); if (carry >= st) carry = 0;
        } };
    if (g_plTool == 0) { for (int r = 0; r < g_plRows; ++r) along(g_plZone, false, (r - (g_plRows - 1) / 2.0f) * st); }
    else if (g_plMode == 1) { auto sh = PlShape(true); for (int r = 0; r < g_plRows; ++r) along(sh, true, -r * st); }   // rows inward (the zone drawn counter-clockwise: left is in)
    else {
        auto sh = PlShape(true); if (sh.size() < 3) return;
        float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f; for (auto& p : sh) { x0 = std::min(x0, p.x); x1 = std::max(x1, p.x); z0 = std::min(z0, p.z); z1 = std::max(z1, p.z); }
        unsigned rnd = 12345; int row = 0;
        for (float z = z0 + st / 2; z < z1; z += st * 0.866f, ++row)        // rows offset by half a step: an even, natural spread
            for (float x = x0 + st / 2 + (row & 1) * st / 2; x < x1; x += st) {
                rnd = rnd * 1664525u + 1013904223u; float jx = (((rnd >> 9) % 1000) / 1000.0f - 0.5f) * st * g_plJitter / 100;
                rnd = rnd * 1664525u + 1013904223u; float jz = (((rnd >> 9) % 1000) / 1000.0f - 0.5f) * st * g_plJitter / 100;
                if (PlInside(sh, x + jx, z + jz)) pts.push_back({ x + jx, 0, z + jz });
            }
    }
    unsigned rnd = 777; int skipped = 0; unsigned rd = 99;
    for (auto& p : pts) {
        rd = rd * 1664525u + 1013904223u; if ((int)((rd >> 8) % 100) >= g_plDensity) continue;   // density: this spot left empty
        p.y = eng::TerrainHeight(p.x, p.z);
        if (eng::Occupied(p.x, p.z) == 1 || p.y < 0.5f) { ++skipped; continue; }   // not on buildings, roads or water
        g_plPts.push_back(p); g_plKinds.push_back(PlPick(rnd));
    }
    char b[160]; snprintf(b, sizeof(b), T("Растений: %d (пропущено на зданиях, дорогах, воде: %d)"), (int)g_plPts.size(), skipped); g_plNote = b;
}

bool g_plForceTab = false;   // (test: the tab opened from outside)
// test: DistrictPlanner.planttest "mode shape step rows half build [type pct type pct ...]" - a square zone of side
// 2 * half round the view centre, the Plants tab opened, planted when build is 1
static void PlantTestTick() {
    std::wstring fn = GameDir() + L"DistrictPlanner.planttest";
    FILE* f = _wfopen(fn.c_str(), L"r"); if (!f) return;
    int mode = 2, shape = 0, rows = 1, build = 0; float step = 8, half = 40; char ty[64]; int pc;
    std::vector<std::pair<std::string, int>> mix;
    if (fscanf(f, "%d %d %f %d %f %d", &mode, &shape, &step, &rows, &half, &build) >= 5) while (fscanf(f, "%63s %d", ty, &pc) == 2) mix.push_back({ ty, pc });
    fclose(f); V3 c; if (!ViewCentre(c) || eng::InstantBusy()) return; DeleteFileW(fn.c_str());
    g_plMode = mode == 0 ? 2 : mode; g_plTool = mode == 0 ? 0 : 3; g_plShape = shape; g_plStep = step; g_plRows = rows; g_plMix = mix;
    g_plZone = { { c.x - half, 0, c.z - half }, { c.x + half, 0, c.z - half }, { c.x + half, 0, c.z + half }, { c.x - half, 0, c.z + half } };
    if (g_plTool == 0) g_plZone = { { c.x - half, 0, c.z - half }, { c.x, 0, c.z + half * 0.3f }, { c.x + half, 0, c.z - half * 0.2f } };   // (a line of 3 points)
    g_parkOpen = true; g_plForceTab = true; g_plTab = true; PlGenerate();
    Log("planttest: mode %d shape %d step %.1f rows %d: %s", mode, shape, step, rows, g_plNote.c_str());
    if (build) PlantsBuild();
}
static void PlantsDraw() {
    PlantTestTick();
    if (!g_plTab || !g_parkOpen) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (g_plZone.size() >= 2) {
        std::vector<V3> line; for (auto p : (g_plTool == 0 ? g_plZone : PlShape(true))) { p.y = eng::TerrainHeight(p.x, p.z) + 1; line.push_back(p); }
        if (g_plTool != 0 && !line.empty()) line.push_back(line.front());
        DrawPolyline(dl, line, IM_COL32(60, 140, 60, 200), 2.0f);
    }
    for (size_t i = 0; i < g_plPts.size(); ++i) { V3 w = g_plPts[i]; w.y += 1; ImVec2 s; if (!Proj(w, s)) continue;
        const bool bush = PlantKind(g_plKinds[i]) == 2;
        dl->AddCircleFilled(s, bush ? 3.5f : 5.0f, bush ? IM_COL32(120, 170, 60, 230) : IM_COL32(40, 120, 50, 230)); }
}

static void PlantsBuild() {
    if (g_plPts.empty() || eng::InstantBusy()) return;
    std::vector<eng::InstantJob> jobs;
    for (size_t i = 0; i < g_plPts.size(); ++i) { eng::InstantJob j; j.kind = 6; j.type = g_plKinds[i]; j.a = g_plPts[i]; jobs.push_back(j); }
    eng::QueueInstant(jobs);
    Log("plants tab: %d plants queued (mode %d, shape %d, step %.1f m, rows %d, %d kinds picked)", (int)jobs.size(), g_plMode, g_plShape, g_plStep, g_plRows, (int)g_plMix.size());
}

// the drawing tools of the tab: line, square, circle, polygon, brush
static void PlantsToolsUI() {
    const char* nm[5] = { T("Линия"), T("Квадрат"), T("Круг"), T("Многоугольник"), T("Кисть") };
    const int tool[5] = { 1, 0, 0, 1, 2 }, shape[5] = { 3, 1, 2, 0, 0 };
    ImGui::BeginDisabled(!eng::Ready());
    for (int t = 0; t < 5; ++t) {
        if (t) FlowSameLine(BtnW(nm[t], false));
        const bool active = g_pick && g_pickPark && g_plTool == t;
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.43f, 0.22f, 1));
        if (ImGui::Button(active ? T("Отмена") : nm[t])) {
            g_pick = !active; g_pickPark = !active; g_drawTool = tool[t]; g_pickShape = active ? 0 : shape[t]; g_pickZone = false; g_draft.clear(); g_brushCells.clear();
            g_plTool = t; if (t != 0 && g_plMode == 0) g_plMode = 2; }
        if (active) ImGui::PopStyleColor();
    }
    if (g_plTool == 4 && g_pickPark) {
        ImGui::SetNextItemWidth(FitW(160)); ImGui::SliderFloat(NL(T("радиус кисти, м")), &g_brushR, 10, 150, "%.0f");
        if (g_pick && !g_brushCells.empty()) { FlowSameLine(BtnW(T("Готово"), true)); if (ImGui::SmallButton(T("Готово"))) FinishBrush(); }
    }
    ImGui::EndDisabled();
}
// the tab's body (below its drawing tools)
static void PlantsTabUI() {
    bool re = false;
    if (g_plTool == 0) { ImGui::TextDisabled("%s", T("Линия: растения полосой вдоль неё.")); }
    else {
        const char* modes[2] = { T("по краю фигуры"), T("по всей площади") };
        int m = g_plMode == 2 ? 1 : 0;
        ImGui::SetNextItemWidth(FitW(220)); if (ImGui::Combo(NL(T("как сажать")), &m, modes, 2)) { g_plMode = m ? 2 : 1; re = true; }
    }
    ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderFloat(NL(T("расстояние между растениями, м")), &g_plStep, 2, 40, "%.1f");
    ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderInt(NL(T("плотность посадки, %")), &g_plDensity, 5, 100);
    ImGui::SetItemTooltip("%s", T("Сколько мест из возможных получат растение: 100 % — все подряд, 50 % — примерно каждое второе вразброс."));
    if (g_plTool == 0 || g_plMode != 2) { ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderInt(NL(T("рядов")), &g_plRows, 1, 6); }
    else { ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderInt(NL(T("неровность посадки, %")), &g_plJitter, 0, 60); }
    // the plants and their shares
    ImGui::SeparatorText(T("Растения"));
    {   std::vector<std::string> sel; for (auto& m : g_plMix) sel.push_back(m.first);
        if (PlantPicker(NL(T("виды")), sel, T("авто — смесь деревьев"))) {
            std::vector<std::pair<std::string, int>> nm;
            for (auto& s : sel) { int pc = 0; for (auto& m : g_plMix) if (m.first == s) pc = m.second; nm.push_back({ s, pc }); }
            // new ones share what is left evenly
            int used = 0, fresh = 0; for (auto& m : nm) { if (m.second > 0) used += m.second; else ++fresh; }
            for (auto& m : nm) if (m.second <= 0) m.second = fresh ? std::max(1, (100 - std::min(used, 99)) / fresh) : 0;
            g_plMix = nm; re = true;
        }
        for (size_t i = 0; i < g_plMix.size(); ++i) {
            ImGui::PushID((int)i);
            if (void* ic = Icon(g_plMix[i].first.c_str())) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(20, 20)); FlowSameLine(); }
            ImGui::SetNextItemWidth(FitW(150)); re |= ImGui::SliderInt(NL(g_plMix[i].first.c_str()), &g_plMix[i].second, 0, 100, "%d %%");
            ImGui::PopID();
        }
        if (g_plMix.size() > 1) { int tot = 0; for (auto& m : g_plMix) tot += m.second;
            char t[96]; snprintf(t, sizeof(t), T("сумма %d %% (доли считаются от суммы)"), tot); ImGui::TextDisabled("%s", t); }
    }
    static size_t lastZone = 0; if (g_plZone.size() != lastZone) { lastZone = g_plZone.size(); re = true; }
    static V3 lastFirst{}; if (!g_plZone.empty() && (g_plZone[0].x != lastFirst.x || g_plZone[0].z != lastFirst.z)) { lastFirst = g_plZone[0]; re = true; }
    if (re) PlGenerate();
    if (g_plZone.size() < 2) ImGui::TextDisabled("%s", T("Нарисуйте линию или фигуру кнопками выше."));
    if (!g_plNote.empty()) ImGui::TextWrapped("%s", g_plNote.c_str());
    ImGui::BeginDisabled(g_plPts.empty() || eng::InstantBusy() || !eng::InstantSupported());
    if (ImGui::Button(T("Посадить"), ImVec2(220, 0))) PlantsBuild();
    ImGui::EndDisabled();
    FlowSameLine(BtnW(T("Сбросить"), false));
    if (ImGui::Button(T("Сбросить"), ImVec2(120, 0))) { g_plZone.clear(); g_plPts.clear(); g_plKinds.clear(); g_plNote.clear(); }
}

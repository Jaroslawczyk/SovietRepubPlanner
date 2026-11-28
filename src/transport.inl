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

// ---- Infrastructure (first step): points on the map -> a road of the chosen type through them, straight pieces.
// Terrain-following routes, bridges, tunnels and the 4 modes come next (docs/roadmap.md, section 5).
static bool g_infOpen = false, g_infPick = false; static std::vector<V3> g_infPts; static int g_infRoad = 1; static std::string g_infNote;
void InfPicking() {
    if (!g_infPick) return;
    ImGuiIO& io = ImGui::GetIO();
    V3 hit; bool ok = !io.WantCaptureMouse && eng::ScreenToTerrain(io.MousePos.x, io.MousePos.y, io.DisplaySize.x, io.DisplaySize.y, hit);
    if (ImGui::IsMouseClicked(1)) { g_infPick = false; return; }
    if (ok && ImGui::IsMouseClicked(0) && g_infPts.size() < 64) g_infPts.push_back(hit);
}
void InfDraw() {
    if (!g_infOpen || g_infPts.empty()) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    std::vector<V3> line;
    for (size_t i = 0; i < g_infPts.size(); ++i) {
        if (i) for (int k = 1; k <= 20; ++k) { V3 a = g_infPts[i - 1], b = g_infPts[i]; V3 w{ a.x + (b.x - a.x) * k / 20, 0, a.z + (b.z - a.z) * k / 20 }; w.y = eng::TerrainHeight(w.x, w.z) + 1; line.push_back(w); }
        else { V3 w = g_infPts[0]; w.y += 1; line.push_back(w); }
    }
    DrawPolyline(dl, line, IM_COL32(90, 90, 90, 230), 5.0f);
    for (auto& p : g_infPts) { ImVec2 sp; if (Proj(p, sp)) dl->AddCircleFilled(sp, 6, IM_COL32(146, 45, 38, 255)); }
}
void InfPanel() {
    ImGui::SetNextWindowSize(ImVec2(480, 330), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(760, 110), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("##dp_infra", &g_infOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    ImGui::TextColored(ImVec4(0.57f, 0.18f, 0.15f, 1), "%s", T("Инфраструктура: дорога по точкам"));
    ImGui::Separator();
    if (ImGui::Button(g_infPick ? T("Готово (ПКМ)") : T("Точки на карте"))) g_infPick = !g_infPick;
    ImGui::SameLine(); if (ImGui::Button(T("Очистить"))) g_infPts.clear();
    ImGui::SameLine(); if (!g_infPts.empty() && ImGui::Button(T("Убрать последнюю"))) g_infPts.pop_back();
    const char* roads[] = { T("грунтовая"), T("гравийная"), T("асфальт"), T("асфальт с тротуарами") };
    int ri = g_infRoad + 1; ImGui::SetNextItemWidth(220); if (ImGui::Combo(T("дорога"), &ri, roads, 4)) g_infRoad = ri - 1;
    float L = 0; for (size_t i = 1; i < g_infPts.size(); ++i) L += hypotf(g_infPts[i].x - g_infPts[i - 1].x, g_infPts[i].z - g_infPts[i - 1].z);
    ImGui::Text(T("Точек: %d, длина %.0f м"), (int)g_infPts.size(), L);
    ImGui::BeginDisabled(g_infPts.size() < 2 || eng::InstantBusy());
    if (ImGui::Button(T("Построить"))) {
        std::vector<eng::InstantJob> jobs;
        for (size_t i = 1; i < g_infPts.size(); ++i) {           // pieces of at most 60 m, as the street builder does
            V3 a = g_infPts[i - 1], b = g_infPts[i]; float d = hypotf(b.x - a.x, b.z - a.z); int n = std::max(1, (int)ceilf(d / 60));
            for (int k = 0; k < n; ++k) {
                eng::InstantJob j; j.kind = 1; j.lineType = g_infRoad;
                j.a = { a.x + (b.x - a.x) * k / n, 0, a.z + (b.z - a.z) * k / n }; j.b = { a.x + (b.x - a.x) * (k + 1) / n, 0, a.z + (b.z - a.z) * (k + 1) / n };
                jobs.push_back(j);
            }
        }
        eng::QueueInstant(jobs);
        char t[96]; snprintf(t, sizeof(t), T("В очереди %d кусков дороги"), (int)jobs.size()); g_infNote = t;
        Log("infrastructure: %d road pieces queued through %d points", (int)jobs.size(), (int)g_infPts.size());
    }
    ImGui::EndDisabled();
    if (!g_infNote.empty()) ImGui::TextWrapped("%s", g_infNote.c_str());
    ImGui::Separator();
    ImGui::TextWrapped("%s", T("Следующий шаг: путь по рельефу с ограничением уклона, мосты и тоннели, режимы «баланс / экономия / кратчайший / по ландшафту», ж/д и развязки."));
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
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}
void SettingsPanel();
// test: DistrictPlanner.uitest = "tr <km> <passengers a day>" | "inf" | "set" | "off" - opens a panel (screenshots)
static void UiTestTick() {
    static DWORD last = 0; if (GetTickCount() - last < 1000) return; last = GetTickCount();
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

// ===== Industrial zone (included into ui.cpp inside its anonymous namespace, after parks.inl) =====
// The buildings of the production chain from the "Промышленность" tab are laid out in a zone the player outlines:
// bands of two rows facing a street (road connections towards it), the bands' streets joined by a cross street at
// the zone's start edge. Built with the same instant jobs as the district: streets cut at every driveway point (the
// game refuses a street end on the middle of another street), the buildings, then a driveway check / repair for
// each building (job kind 5). Not yet: utilities for the factories, logistics (storages, stations), joining the
// zone's streets to the game's roads.

struct IndItem { int type; float u, v, w, d; int rot; float ou, ov; float cu, cv; };   // cu/cv: road connection
struct IndZone {
    bool ok = false;
    Area a;
    std::vector<IndItem> items;
    std::vector<PathSeg> roads;          // already cut into pieces
    int wanted = 0, skipped = 0;
} g_indZone;
bool g_pickInd = false;
int  g_indRun = 0, g_indJobsB = 0, g_indJobsR = 0, g_indJobsD = 0;
float g_indSetback = 9, g_indGap = 6;
std::string g_indNote;
const float kIndRoadHalf = 6;

// the buildings of the current chain (counts rounded up), biggest first
std::vector<int> IndChainBuildings() {
    std::vector<int> out;
    static std::vector<std::string> prods = IndProducts();
    if (g_indImport.size() != prods.size()) g_indImport.assign(prods.size(), 0);
    if (g_indProduct < 0) for (size_t i = 0; i < prods.size(); ++i) if (prods[i] == "steel") g_indProduct = (int)i;
    if (g_indProduct < 0 || g_indProduct >= (int)prods.size()) return out;
    std::vector<ChainRow> rows;
    IndChain(prods[g_indProduct], g_indPerYear / 365.0f, 0, prods, rows);
    for (auto& r : rows) if (r.type >= 0) for (int k = 0; k < (int)ceilf(r.count - 0.01f) && out.size() < 60; ++k) out.push_back(r.type);
    const auto& all = catalog::All();
    std::stable_sort(out.begin(), out.end(), [&](int x, int y) { return std::max(all[x].sx, all[x].sz) > std::max(all[y].sx, all[y].sz); });
    return out;
}

// rotation whose road connection points along (0, want) in v; returns -1 without a road connection
int IndRot(const BuildingType& t, float want, const Conn** cOut) {
    int best = -1; float bv = 0.3f;
    for (auto& c : t.conns) {
        if (c.kind != 1) continue;
        for (int rot = 0; rot < 4; ++rot) {
            V2 n = ParkTurn(rot, c.dx, c.dz); float l = hypotf(n.u, n.v);
            if (l < 0.01f) continue;
            float s = n.v / l * want;
            if (s > bv) { bv = s; best = rot; *cOut = &c; }
        }
    }
    return best;
}

void GenIndustry() {
    IndZone& z = g_indZone; Area& a = z.a;
    z.items.clear(); z.roads.clear(); z.skipped = 0;
    const auto& all = catalog::All();
    std::vector<int> todo = IndChainBuildings();
    z.wanted = (int)todo.size();
    if (todo.empty()) { g_indNote = T("Цепочка пуста: выберите продукт и выпуск."); Log("industry zone: the chain is empty"); return; }
    auto groundOk = [&](float u0, float v0, float u1, float v1) {
        for (float u = u0; u <= u1 + 0.01f; u += 5) for (float v = v0; v <= v1 + 0.01f; v += 5) {
            float uu = std::min(u, u1), vv = std::min(v, v1);
            if (!PolyContains(a.local, uu, vv)) return false;
            V3 w = LocalToWorld(a, uu, vv, 0);
            if (eng::Occupied(w.x, w.z)) return false;
        }
        return true;
    };
    const float crossU = a.minU + 4 + kIndRoadHalf;          // the cross street along v
    const float rowStart = crossU + kIndRoadHalf + g_indSetback;
    std::vector<float> bandRoadV;
    std::vector<std::vector<float>> cutsAt;                    // per band: driveway points along its street
    std::vector<float> bandEndU;
    float vStart = a.minV + 4;
    size_t next = 0;
    while (next < todo.size() && vStart < a.maxV - 20) {
        // the band's row depth: the deepest of the next buildings (rotated to face the street)
        float D = 0;
        for (size_t k = next; k < todo.size() && k < next + 6; ++k) { const Conn* c = nullptr; int r = IndRot(all[todo[k]], 1, &c); float d = (r & 1) ? all[todo[k]].sx : all[todo[k]].sz; if (r < 0) d = all[todo[k]].sz; D = std::max(D, d); }
        float roadV = vStart + D + g_indSetback + kIndRoadHalf;
        if (roadV + kIndRoadHalf > a.maxV) break;
        float u[2] = { rowStart, rowStart };
        std::vector<float> cuts; float endU = rowStart;
        bool any = false;
        for (size_t k = next; k < todo.size();) {
            int t = todo[k];
            bool placed = false;
            int first = u[1] < u[0] ? 1 : 0;                         // the shorter row first: both sides of the street fill
            for (int si = 0; si < 2 && !placed; ++si) {
                int side = si ? 1 - first : first;                    // 0 = south row (faces +v), 1 = north row (faces -v)
                const Conn* c = nullptr;
                int rot = IndRot(all[t], side == 0 ? 1.0f : -1.0f, &c);
                if (rot < 0) { rot = side == 0 ? 0 : 2; c = nullptr; }
                float w = (rot & 1) ? all[t].sz : all[t].sx, d = (rot & 1) ? all[t].sx : all[t].sz;
                float frontV = side == 0 ? roadV - kIndRoadHalf - g_indSetback : roadV + kIndRoadHalf + g_indSetback;
                float cv = side == 0 ? frontV - d / 2 : frontV + d / 2;
                for (float cu = u[side] + w / 2; cu + w / 2 < a.maxU - 4; cu += 5) {
                    if (side == 1 && roadV + kIndRoadHalf + g_indSetback + d > a.maxV) break;
                    if (!groundOk(cu - w / 2 - 2, cv - d / 2 - 2, cu + w / 2 + 2, cv + d / 2 + 2)) continue;
                    V2 off = ParkTurn(rot, all[t].cx, all[t].cz);
                    IndItem it{ t, cu, cv, w, d, rot, cu - off.u, cv - off.v, cu, cv };
                    if (c) { V2 o = ParkTurn(rot, c->x, c->z); it.cu = it.ou + o.u; it.cv = it.ov + o.v; }
                    z.items.push_back(it);
                    cuts.push_back(it.cu);
                    u[side] = cu + w / 2 + g_indGap;
                    endU = std::max(endU, cu + w / 2);
                    placed = true; any = true;
                    break;
                }
            }
            if (placed) { todo.erase(todo.begin() + k); continue; }
            ++k;                                                    // does not fit in this band: try the next building
        }
        if (any) { bandRoadV.push_back(roadV); cutsAt.push_back(cuts); bandEndU.push_back(endU); }
        vStart = roadV + kIndRoadHalf + g_indSetback + D + 10;
        if (!any && next >= todo.size()) break;
    }
    z.skipped = (int)todo.size();
    // streets: each band's street from the cross street to past its last building, cut at the driveway points
    // (merged when closer than 10 m), the cross street cut at every band street
    auto addCut = [&](bool alongU, float fixed, float from, float to, std::vector<float> cuts) {
        cuts.push_back(from); cuts.push_back(to);
        std::sort(cuts.begin(), cuts.end());
        std::vector<float> c2;
        for (float x : cuts) { if (x < from - 0.01f || x > to + 0.01f) continue; if (c2.empty() || x - c2.back() >= 10) c2.push_back(x); else if (x == to) c2.back() = to; }
        for (size_t i = 0; i + 1 < c2.size(); ++i) z.roads.push_back(alongU ? PathSeg{ c2[i], fixed, c2[i + 1], fixed } : PathSeg{ fixed, c2[i], fixed, c2[i + 1] });
    };
    for (size_t b = 0; b < bandRoadV.size(); ++b) addCut(true, bandRoadV[b], crossU, bandEndU[b] + 5, cutsAt[b]);
    if (bandRoadV.size() > 1) addCut(false, crossU, bandRoadV.front(), bandRoadV.back(), bandRoadV);
    z.ok = true;
    char b[220];
    snprintf(b, sizeof(b), T("Размещено зданий %d из %d, улиц %d отрезков%s"), (int)z.items.size(), z.wanted, (int)z.roads.size(),
             z.skipped ? T(" — остальные не поместились, увеличьте зону") : "");
    g_indNote = b;
    Log("industry zone: %d of %d buildings placed, %d bands, %d street pieces", (int)z.items.size(), z.wanted, (int)bandRoadV.size(), (int)z.roads.size());
}

void SetIndArea(const std::vector<V3>& pts) {
    IndZone& z = g_indZone;
    z = IndZone();
    Area& a = z.a; a.ok = true; a.pts = pts;
    size_t n = pts.size(), best = 0; float bl = -1;
    for (size_t i = 0; i < n; ++i) { const V3 &x = pts[i], &y = pts[(i + 1) % n]; float l = hypotf(y.x - x.x, y.z - x.z); if (l > bl) { bl = l; best = i; } }
    const V3 &x = pts[best], &y = pts[(best + 1) % n];
    a.ux = (y.x - x.x) / bl; a.uz = (y.z - x.z) / bl; a.vx = -a.uz; a.vz = a.ux; a.o = x;
    a.minU = a.minV = 1e9f; a.maxU = a.maxV = -1e9f;
    for (auto& q : pts) { V2 l = WorldToLocal(a, q); a.local.push_back(l); a.minU = std::min(a.minU, l.u); a.maxU = std::max(a.maxU, l.u); a.minV = std::min(a.minV, l.v); a.maxV = std::max(a.maxV, l.v); }
    GenIndustry();
}

void IndBuild() {
    IndZone& z = g_indZone;
    if (eng::InstantBusy() || !z.ok) return;
    const auto& all = catalog::All();
    std::vector<eng::InstantJob> jobs;
    for (auto& r : z.roads) {
        if (hypotf(r.u2 - r.u1, r.v2 - r.v1) < 9) continue;    // the game refuses roads under ~9 m
        eng::InstantJob j; j.kind = 1; j.lineType = 1;         // asphalt
        j.a = LocalToWorld(z.a, r.u1, r.v1, 0); j.b = LocalToWorld(z.a, r.u2, r.v2, 0);
        jobs.push_back(j);
    }
    g_indJobsR = (int)jobs.size();
    for (auto& it : z.items) {
        eng::InstantJob j; j.kind = 0; j.type = all[it.type].id;
        j.a = LocalToWorld(z.a, it.ou, it.ov, 0);
        j.rot = g_buildRotSign * (atan2f(z.a.uz, z.a.ux) + it.rot * kPi / 2);
        jobs.push_back(j);
    }
    g_indJobsB = (int)z.items.size();
    for (auto& it : z.items) {
        eng::InstantJob j; j.kind = 5; j.a = LocalToWorld(z.a, it.ou, it.ov, 0); j.lineType = 1;
        jobs.push_back(j);
    }
    g_indJobsD = (int)z.items.size();
    eng::QueueInstant(jobs);
    g_indRun = 1;
    Log("industry build: %d street pieces, %d buildings, %d driveway checks queued", g_indJobsR, g_indJobsB, g_indJobsD);
}

void IndTick() {
    if (g_indRun == 1 && !eng::InstantBusy()) {
        std::vector<int> c; eng::InstantResults(c);
        int r = 0, b = 0, d = 0;
        for (size_t i = 0; i < c.size(); ++i) {
            if ((int)i < g_indJobsR) r += c[i] == 1;
            else if ((int)i < g_indJobsR + g_indJobsB) b += c[i] == -1;
            else d += c[i] == 1;
        }
        char t[200]; snprintf(t, sizeof(t), T("Построено: улиц %d/%d, зданий %d/%d, подъездов %d/%d"), r, g_indJobsR, b, g_indJobsB, d, g_indJobsD);
        g_indNote = t; g_indRun = 0;
        Log("industry summary: streets %d/%d, buildings %d/%d, driveways %d/%d", r, g_indJobsR, b, g_indJobsB, d, g_indJobsD);
        diag::Count("industry.buildings_all_ok", b == g_indJobsB);
        diag::Count("industry.driveways_all_ok", d == g_indJobsD);
        diag::DumpNow("industry build finished");
    }
    // test: DistrictPlanner.indtest = a 400 x 260 m zone at the view centre for the current chain, laid out and built
    static DWORD last = 0;
    if (GetTickCount() - last > 1000 && eng::Ready()) {
        last = GetTickCount();
        if (DeleteFileW((GameDir() + L"DistrictPlanner.indtest").c_str())) {
            V3 c; if (ViewCentre(c)) {
                std::vector<V3> pts = { { c.x - 200, 0, c.z - 130 }, { c.x + 200, 0, c.z - 130 }, { c.x + 200, 0, c.z + 130 }, { c.x - 200, 0, c.z + 130 } };
                for (auto& q : pts) q.y = eng::TerrainHeight(q.x, q.z);
                SetIndArea(pts);
                IndBuild();
            }
        }
    }
}

void DrawIndustry() {
    IndZone& z = g_indZone;
    if (!z.ok) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    DrawPolyline(dl, [&] { auto o = z.a.pts; if (!o.empty()) o.push_back(o[0]); for (auto& q : o) q.y = eng::TerrainHeight(q.x, q.z) + 0.3f; return o; }(), IM_COL32(230, 150, 60, 210), 2.0f);
    for (auto& r : z.roads) DrawPolyline(dl, Sample(z.a, r.u1, r.v1, r.u2, r.v2), IM_COL32(90, 90, 90, 230), 6.0f);
    for (auto& it : z.items) {
        V3 c[4] = { LocalToWorld(z.a, it.u - it.w / 2, it.v - it.d / 2), LocalToWorld(z.a, it.u + it.w / 2, it.v - it.d / 2),
                    LocalToWorld(z.a, it.u + it.w / 2, it.v + it.d / 2), LocalToWorld(z.a, it.u - it.w / 2, it.v + it.d / 2) };
        ImVec2 s[4]; bool ok = true;
        for (int k = 0; k < 4; ++k) ok &= Proj(c[k], s[k]);
        if (!ok) continue;
        dl->AddQuadFilled(s[0], s[1], s[2], s[3], IM_COL32(200, 120, 60, 150));
        dl->AddQuad(s[0], s[1], s[2], s[3], IM_COL32(40, 20, 10, 255), 1.5f);
        ImVec2 cp; if (Proj(LocalToWorld(z.a, it.cu, it.cv), cp)) dl->AddCircleFilled(cp, 4, IM_COL32(60, 60, 60, 255));
    }
}

void IndZoneUi() {
    ImGui::SeparatorText(T("Промзона на карте"));
    ImGui::TextWrapped("%s", T("Отметьте зону: здания цепочки встанут рядами вдоль улиц, въездами к улице. Подъезды проверяются после постройки. Сети и склады пока не строятся."));
    ImGui::BeginDisabled(!eng::Ready());
    const char* names[3] = { T("Прямоугольник"), T("Многоугольник"), T("Кисть") };
    for (int t = 0; t < 3; ++t) {
        if (t) ImGui::SameLine();
        bool active = g_pick && g_pickInd && g_drawTool == t;
        if (ImGui::Button(active ? T("Отмена") : names[t], ImVec2(118, 0))) { g_pick = !active; g_pickInd = !active; g_pickPark = false; g_drawTool = t; g_draft.clear(); g_brushCells.clear(); }
    }
    if (g_drawTool == 2 && g_pickInd && g_pick && !g_brushCells.empty()) { ImGui::SameLine(); if (ImGui::SmallButton(T("Готово"))) FinishBrush(); }
    ImGui::EndDisabled();
    bool re = false;
    ImGui::SetNextItemWidth(160); re |= ImGui::SliderFloat(T("отступ от улицы, м"), &g_indSetback, 6, 20, "%.0f");
    ImGui::SameLine(); ImGui::SetNextItemWidth(160); re |= ImGui::SliderFloat(T("зазор между зданиями, м"), &g_indGap, 3, 20, "%.0f");
    if (re && g_indZone.ok && !ImGui::IsMouseDown(0)) GenIndustry();
    if (!g_indNote.empty()) ImGui::TextWrapped("%s", g_indNote.c_str());
    ImGui::BeginDisabled(!g_indZone.ok || g_indZone.items.empty() || eng::InstantBusy() || !eng::InstantSupported());
    if (ImGui::Button(T("Построить промзону"), ImVec2(220, 0))) IndBuild();
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(T("Разложить заново"), ImVec2(160, 0)) && g_indZone.ok) GenIndustry();
    ImGui::SameLine();
    if (ImGui::Button(T("Сбросить##ind"), ImVec2(110, 0))) { g_indZone = IndZone(); g_indNote.clear(); }
}

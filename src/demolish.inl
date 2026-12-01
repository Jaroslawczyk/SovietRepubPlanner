// ===== Demolition (user, 2026-12-01: "a delete item in the menu - mark a zone (rectangle, polygon, brush), press delete,
// confirm, and everything in it goes: trees, houses, roads") =====
// Included into ui.cpp after zone.inl (uses its network list kZoneNets, ZoneInside-style test and the area picker).
//
// How the game removes things (in game 2026-12-01, sandbox without limits):
// - a building or a construction site: the call behind the script command Building_Demolish (11012),
//   exe 0x181190(G, building, 1, 1, 0, 0, 0) - the mod's build job kind 15; the kiosk site was gone at once;
// - roads, footpaths, rails, wires and trees: the game's area demolition tool terrain_demolish dragged with the mouse
//   (a brush of ~7 m: a drag across four test roads removed them, the trees under it too). Called directly (update
//   type 101 / start / commit on the road manager) it committed but removed nothing, so the mod drags the real mouse
//   in lanes 10 m apart over the zone, as the line tools are driven - the zone has to be on the screen.

bool g_delOpen = false, g_pickDel = false;
static ZoneArea g_del;
static std::vector<eng::ZoneBld> g_delB;
static int g_delNets[4] = {};                 // pieces in the zone: roads, footpaths, rails, other lines
static std::vector<V3> g_delTrees;
static bool g_delWantB = true, g_delWantLines = true, g_delWantTrees = true;
static DWORD g_delScanT = 0;
static std::string g_delNote;
static int g_delStage = 0, g_delQueued = 0;                    // 1 buildings queued, 2 brush script running
static LineJob g_delJob;

void SetDelArea(const std::vector<V3>& pts) { g_del.ok = true; g_del.pts = pts; g_delScanT = 0; g_delNote.clear(); }
static bool DelInside(const V3& p) {
    const auto& q = g_del.pts; bool in = false; if (q.size() < 3) return false;
    for (size_t i = 0, j = q.size() - 1; i < q.size(); j = i++)
        if ((q[i].z > p.z) != (q[j].z > p.z) && p.x < (q[j].x - q[i].x) * (p.z - q[i].z) / (q[j].z - q[i].z) + q[i].x) in = !in;
    return in;
}
static void DelScan() {
    std::vector<eng::ZoneBld> all; eng::ZoneScan(all);
    g_delB.clear(); for (auto& b : all) if (DelInside(b.pos)) g_delB.push_back(b);
    for (int& n : g_delNets) n = 0;
    for (int k = 0; k < kZoneNetN; ++k) {
        std::vector<eng::NetPiece> P; std::vector<eng::NetNode> N; eng::ListNetPieces(kZoneNets[k].mgr, P, N);
        int slot = kZoneNets[k].mgr == 0xf7a0 ? 0 : kZoneNets[k].mgr == 0xf968 ? 1 : kZoneNets[k].mgr == 0xf908 ? 2 : 3;
        for (auto& pc : P) for (auto& p : pc.pts) if (DelInside(p)) { ++g_delNets[slot]; break; }
    }
    std::vector<V3> tr; if (eng::TakeTreeScan(tr)) { g_delTrees.clear(); for (auto& t : tr) if (DelInside(t)) g_delTrees.push_back(t); }
    V3 mn{ 1e9f, 0, 1e9f }, mx{ -1e9f, 0, -1e9f };
    for (auto& p : g_del.pts) { mn.x = std::min(mn.x, p.x); mn.z = std::min(mn.z, p.z); mx.x = std::max(mx.x, p.x); mx.z = std::max(mx.z, p.z); }
    if ((mx.x - mn.x) * (mx.z - mn.z) < 4e6f) eng::RequestTreeScan(mn, mx);
}
// lanes of the brush over the zone: 8 m apart, inside the outline by 3 m, points every 6 m (5 m in: a road 3 m inside the edge stayed)
static void DelLanes(LineJob& job) {
    job = LineJob();
    V3 mn{ 1e9f, 0, 1e9f }, mx{ -1e9f, 0, -1e9f };
    for (auto& p : g_del.pts) { mn.x = std::min(mn.x, p.x); mn.z = std::min(mn.z, p.z); mx.x = std::max(mx.x, p.x); mx.z = std::max(mx.z, p.z); }
    auto inner = [&](float x, float z) {     // inside and 3 m from the outline
        V3 p{ x, 0, z }; if (!DelInside(p)) return false;
        for (int k = 0; k < 8; ++k) { float a = k * kPi / 4; V3 q{ x + cosf(a) * 3, 0, z + sinf(a) * 3 }; if (!DelInside(q)) return false; }
        return true;
    };
    auto step = [&](const V3& w, int action, int frames) { V3 q = w; q.y = eng::TerrainHeight(q.x, q.z); job.pos.push_back(q); job.action.push_back(action); job.frames.push_back(frames); };
    int lane = 0;
    for (float z = mn.z + 3; z <= mx.z - 3 + 0.01f; z += 8, ++lane) {
        std::vector<float> xs; for (float x = mn.x + 3; x <= mx.x - 3 + 0.01f; x += 6) xs.push_back(x);
        if (lane & 1) std::reverse(xs.begin(), xs.end());
        bool down = false; V3 last{};
        for (float x : xs) {
            bool in = inner(x, z); V3 w{ x, 0, z };
            if (in) { if (!down) { step(w, 0, 8); down = true; } step(w, 3, 3); last = w; }
            else if (down) { step(last, 0, 4); ++job.lines; down = false; }
        }
        if (down) { step(last, 0, 4); ++job.lines; }
    }
    if (job.pos.empty()) {          // a small zone: one stroke through its middle
        V3 c{ (mn.x + mx.x) / 2, 0, (mn.z + mx.z) / 2 }; step(c, 0, 8); step(c, 3, 6); step(c, 0, 4); job.lines = 1;
    }
}
static bool DelOnScreen(const LineJob& job) { for (auto& p : job.pos) if (!Clickable(p)) return false; return true; }

static void DelRun() {
    const auto& all = catalog::All(); (void)all;
    int nb = 0;
    if (g_delWantB && !g_delB.empty()) {
        std::vector<eng::InstantJob> jobs;
        for (auto& b : g_delB) { eng::InstantJob j; j.kind = 15; j.a = b.pos; j.type = b.id; jobs.push_back(j); }
        eng::QueueInstant(jobs); nb = (int)jobs.size();
    }
    g_delStage = 1; g_delQueued = nb;
    Log("delete: %d buildings queued, lines %s, trees %s", nb, g_delWantLines ? "yes" : "no", g_delWantTrees ? "yes" : "no");
}
void DeleteTick() {
    if (g_delStage == 1 && !eng::InstantBusy()) {
        int done = 0; if (g_delQueued > 0) { std::vector<int> c; eng::InstantResults(c); for (int x : c) done += x == 1; }   // (results of this delete only)
        char t[160]; snprintf(t, sizeof(t), T("Снесено зданий: %d из %d."), done, g_delQueued); g_delNote = t;
        if ((g_delWantLines && (g_delNets[0] + g_delNets[1] + g_delNets[2] + g_delNets[3]) > 0) || (g_delWantTrees && !g_delTrees.empty())) {
            DelLanes(g_delJob);
            if (!DelOnScreen(g_delJob)) { g_delNote += T(" Дороги и деревья: зона не вся на экране (или под панелями игры) — отдалите камеру и нажмите ещё раз."); g_delStage = 0; }
            else {
                eng::DebugSetTool("terrain_demolish");
                ImVec2 d = ImGui::GetIO().DisplaySize; eng::StartScript(g_delJob.pos, g_delJob.action, g_delJob.frames, d.x, d.y);
                g_delStage = 2; Log("delete: brush over %d lanes, %d steps", g_delJob.lines, (int)g_delJob.pos.size());
            }
        } else g_delStage = 0;
        g_delScanT = 0;
    } else if (g_delStage == 2 && !eng::ScriptActive()) {
        eng::DebugSetTool("");            // the demolition tool off again
        g_delStage = 0; g_delScanT = 0; g_delNote += T(" Дороги, сети и деревья снесены кистью игры.");
        Log("delete: brush done");
    }
    // test: DistrictPlanner.deltest2 "x z half [b l t]" - the zone square, everything chosen deleted at once (no confirmation)
    std::wstring fn = GameDir() + L"DistrictPlanner.deltest2";
    if (g_delStage == 0 && GetFileAttributesW(fn.c_str()) != INVALID_FILE_ATTRIBUTES && !eng::InstantBusy()) {
        float x = 0, z = 0, h = 40; int wb = 1, wl = 1, wt = 1;
        { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%f %f %f %d %d %d", &x, &z, &h, &wb, &wl, &wt); fclose(f); } }
        if (DeleteFileW(fn.c_str())) {
            std::vector<V3> pts = { { x - h, 0, z - h }, { x + h, 0, z - h }, { x + h, 0, z + h }, { x - h, 0, z + h } };
            for (auto& p : pts) p.y = eng::TerrainHeight(p.x, p.z);
            SetDelArea(pts); g_delOpen = true; DelScan();
            g_delWantB = wb != 0; g_delWantLines = wl != 0; g_delWantTrees = wt != 0;
            Log("deltest2: zone %.0f %.0f +-%.0f: %d buildings, roads %d, footpaths %d, rails %d, other %d", x, z, h, (int)g_delB.size(), g_delNets[0], g_delNets[1], g_delNets[2], g_delNets[3]);
            DelRun();
        }
    }
}

void DeleteWindow() {
    ImGui::SetNextWindowSize(ImVec2(470, 420), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(760, 140), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(T("Удаление##dp_delete"), &g_delOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; } WrapText();
    ImGui::TextWrapped("%s", T("Отметьте зону — всё в ней (здания и стройки, дороги, дорожки, ж/д, сети, деревья) будет снесено после подтверждения."));
    ImGui::BeginDisabled(!eng::Ready() || g_delStage != 0);
    const char* names[3] = { T("Прямоугольник"), T("Многоугольник"), T("Кисть") };
    for (int t = 0; t < 3; ++t) {
        if (t) FlowSameLine(118 + 4);
        bool active = g_pick && g_pickDel && g_drawTool == t;
        if (ImGui::Button(active ? T("Отмена") : names[t], ImVec2(118, 0))) { g_pick = !active; g_pickDel = !active; g_pickZone = g_pickPark = g_pickInd = false; g_drawTool = t; g_draft.clear(); g_brushCells.clear(); }
    }
    if (g_drawTool == 2 && g_pickDel) {
        ImGui::SetNextItemWidth(FitW(160)); ImGui::SliderFloat(NL(T("радиус кисти, м")), &g_brushR, 10, 300, "%.0f");
        if (g_pick && !g_brushCells.empty()) { FlowSameLine(BtnW(T("Готово"), true)); if (ImGui::SmallButton(T("Готово"))) FinishBrush(); }
    }
    ImGui::EndDisabled();
    if (!g_del.ok) { ImGui::TextDisabled("%s", T("Зона не выбрана.")); ImGui::End(); return; }
    if (g_delStage == 0 && GetTickCount() - g_delScanT > 3000) { g_delScanT = GetTickCount(); DelScan(); }
    int sites = 0; for (auto& b : g_delB) sites += b.site;
    ImGui::Separator();
    ImGui::Checkbox(T("здания и стройки"), &g_delWantB); ImGui::SameLine(); ImGui::TextDisabled(T("%d (строек %d)"), (int)g_delB.size(), sites);
    ImGui::Checkbox(T("дороги, дорожки, ж/д, сети"), &g_delWantLines); ImGui::SameLine();
    ImGui::TextDisabled(T("дорог %d, дорожек %d, ж/д %d, прочих %d кусков"), g_delNets[0], g_delNets[1], g_delNets[2], g_delNets[3]);
    ImGui::Checkbox(T("деревья и кусты"), &g_delWantTrees); ImGui::SameLine(); ImGui::TextDisabled(T("~%d"), (int)g_delTrees.size());
    ImGui::TextDisabled("%s", T("Дороги, сети и деревья сносит кисть игры «Снос» мышью полосами по зоне — зона должна быть видна на экране целиком."));
    ImGui::BeginDisabled(g_delStage != 0 || eng::InstantBusy() || !(g_delWantB || g_delWantLines || g_delWantTrees));
    if (ImGui::Button(T("Удалить всё в зоне…"), ImVec2(-FLT_MIN, 0))) ImGui::OpenPopup("##delconfirm");
    ImGui::EndDisabled();
    if (ImGui::BeginPopupModal("##delconfirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        ImGui::TextUnformatted(T("Снести всё отмеченное в зоне? Вернуть нельзя."));
        if (ImGui::Button(T("Да, снести"), ImVec2(160, 0))) { DelRun(); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine(); if (ImGui::Button(T("Отмена"), ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (g_delStage != 0) ImGui::TextColored(ImVec4(0.6f, 0.2f, 0.1f, 1), "%s", T("Сносится…"));
    if (!g_delNote.empty()) ImGui::TextWrapped("%s", g_delNote.c_str());
    if (ImGui::Button(T("Сбросить зону"))) { g_del = ZoneArea(); g_delB.clear(); g_delTrees.clear(); g_delNote.clear(); }
    ImGui::End();
}

void DrawDelete() {
    if (!g_delOpen || !g_del.ok) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    auto o = g_del.pts; if (o.empty()) return; o.push_back(o[0]);
    for (auto& q : o) q.y = eng::TerrainHeight(q.x, q.z) + 0.3f;
    DrawPolyline(dl, o, IM_COL32(220, 40, 30, 230), 3.0f);
    for (auto& b : g_delB) { ImVec2 s; if (Proj(b.pos, s)) { dl->AddLine(ImVec2(s.x - 7, s.y - 7), ImVec2(s.x + 7, s.y + 7), IM_COL32(220, 40, 30, 240), 3); dl->AddLine(ImVec2(s.x - 7, s.y + 7), ImVec2(s.x + 7, s.y - 7), IM_COL32(220, 40, 30, 240), 3); } }
}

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
static std::vector<V3> g_delTrees, g_delLinePts;   // trees; points of the lines in the zone (which tiles to sweep)
static bool g_delWantB = true, g_delWantLines = true, g_delWantTrees = true;
static DWORD g_delScanT = 0;
static std::string g_delNote;
static int g_delStage = 0, g_delQueued = 0;
static int g_delPass = 0; static DWORD g_delRunAt = 0; static bool g_delPending = false;                    // 1 buildings queued, 2 brush script running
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
    for (int& n : g_delNets) n = 0; g_delLinePts.clear();
    for (int k = 0; k < kZoneNetN; ++k) {
        std::vector<eng::NetPiece> P; std::vector<eng::NetNode> N; eng::ListNetPieces(kZoneNets[k].mgr, P, N);
        int slot = kZoneNets[k].mgr == 0xf7a0 ? 0 : kZoneNets[k].mgr == 0xf968 ? 1 : kZoneNets[k].mgr == 0xf908 ? 2 : 3;
        for (auto& pc : P) { bool in = false;     // points every 8 m along the piece (a straight piece has few of its own)
            for (size_t i = 0; i + 1 < pc.pts.size(); ++i) { const V3 &a = pc.pts[i], &c = pc.pts[i + 1]; int n = std::max(1, (int)(hypotf(c.x - a.x, c.z - a.z) / 8));
                for (int q = 0; q <= n; ++q) { V3 p{ a.x + (c.x - a.x) * q / n, 0, a.z + (c.z - a.z) * q / n }; if (DelInside(p)) { if (!in) ++g_delNets[slot]; in = true; g_delLinePts.push_back(p); } } } }
    }
    std::vector<V3> tr; if (eng::TakeTreeScan(tr)) { g_delTrees.clear(); for (auto& t : tr) if (DelInside(t)) g_delTrees.push_back(t); }
    V3 mn{ 1e9f, 0, 1e9f }, mx{ -1e9f, 0, -1e9f };
    for (auto& p : g_del.pts) { mn.x = std::min(mn.x, p.x); mn.z = std::min(mn.z, p.z); mx.x = std::max(mx.x, p.x); mx.z = std::max(mx.z, p.z); }
    if ((mx.x - mn.x) * (mx.z - mn.z) < 4e6f) eng::RequestTreeScan(mn, mx);
}
// lanes of the brush over the zone: 8 m apart, inside the outline by 3 m, points every 6 m (5 m in: a road 3 m inside the edge stayed)
// (one tile of the zone: lanes on the zone's own grid, only those in [tx0, tx1) x [tz0, tz1))
static void DelLanes(LineJob& job, float tx0 = -1e9f, float tz0 = -1e9f, float tx1 = 1e9f, float tz1 = 1e9f) {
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
        if (z < tz0 || z >= tz1) continue;
        std::vector<float> xs; for (float x = mn.x + 3; x <= mx.x - 3 + 0.01f; x += 6) if (x >= tx0 && x < tx1) xs.push_back(x);
        if (lane & 1) std::reverse(xs.begin(), xs.end());
        bool down = false; V3 last{};
        for (float x : xs) {
            bool in = inner(x, z); V3 w{ x, 0, z };
            if (in) { if (!down) { step(w, 0, 8); down = true; } step(w, 3, 3); last = w; }
            else if (down) { step(last, 0, 4); ++job.lines; down = false; }
        }
        if (down) { step(last, 0, 4); ++job.lines; }
    }
    if (job.pos.empty() && tx0 < -1e8f) {          // a small zone: one stroke through its middle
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
    g_delStage = 1; g_delQueued = nb; g_delPass = 0;
    Log("delete: %d buildings queued, lines %s, trees %s", nb, g_delWantLines ? "yes" : "no", g_delWantTrees ? "yes" : "no");
}
// The run: buildings (one call each) -> trees (forest editor, no mouse) -> roads and lines with the game's brush, the
// zone in 80 m tiles: the view flies to each tile (raised when the tile is not all on the screen) and the mouse
// sweeps it (user, 2026-12-01: a zone larger than the screen kept its trees - the brush could not run at all).
static std::vector<std::array<float, 4>> g_delTiles; static size_t g_delTile = 0; static int g_delWait = 0, g_delRaise = 0, g_delSkipped = 0, g_delSwept = 0, g_delAim = 0;
static void DelFinish() {
    // a second sweep when lines are still there (one of six test roads stayed after the first, in game 2026-12-01)
    if (g_delPass == 0 && !g_delTiles.empty()) {
        DelScan(); g_delPass = 1;
        if (g_delWantLines && (g_delNets[0] + g_delNets[1] + g_delNets[2] + g_delNets[3]) > 0) {
            g_delTiles.clear(); g_delStage = 4; Log("delete: lines left (%d pieces), second sweep", g_delNets[0] + g_delNets[1] + g_delNets[2] + g_delNets[3]); return; }
    }
    eng::DebugSetTool("");
    g_delStage = 0; g_delScanT = 0;
    char t[200]; snprintf(t, sizeof(t), T(" Дороги и сети: пройдено кистью частей %d, пропущено %d."), g_delSwept, g_delSkipped);
    if (!g_delTiles.empty()) g_delNote += t;
    Log("delete: done, %d tiles swept, %d skipped", g_delSwept, g_delSkipped);
}
void DeleteTick() {
    if (g_delPending) {        // the run waits for the tree count of the zone (asked of the forest, comes a frame later)
        if (GetTickCount() - g_delScanT > 400) { g_delScanT = GetTickCount(); DelScan(); }
        if (!g_delWantTrees || !g_delTrees.empty() || GetTickCount() - g_delRunAt > 4000) { g_delPending = false; DelRun(); }
        return;
    }
    const bool lines = g_delWantLines && (g_delNets[0] + g_delNets[1] + g_delNets[2] + g_delNets[3]) > 0;
    if (g_delStage >= 5 && (GetAsyncKeyState(VK_ESCAPE) & 0x8000)) {     // Esc stops the whole sweep, not just one tile
        if (eng::ScriptActive()) eng::StopAutoBuild();
        g_delNote += T(" Остановлено (Esc)."); g_delTiles.clear(); DelFinish(); return;
    }
    if (g_delStage == 1 && !eng::InstantBusy()) {
        int done = 0; if (g_delQueued > 0) { std::vector<int> c; eng::InstantResults(c); for (int x : c) done += x == 1; }   // (results of this delete only)
        char t[160]; snprintf(t, sizeof(t), T("Снесено зданий: %d из %d."), done, g_delQueued); g_delNote = t;
        g_delTiles.clear(); g_delSwept = g_delSkipped = 0;
        if (g_delWantTrees && !g_delTrees.empty()) {
            std::vector<std::pair<V3, V3>> bx;
            for (auto& tr : g_delTrees) bx.push_back({ { tr.x - 1.6f, 0, tr.z - 1.6f }, { tr.x + 1.6f, 0, tr.z + 1.6f } });
            eng::RequestTreeDelete(bx); g_delStage = 3;
        } else g_delStage = 4;
    } else if (g_delStage == 3) {
        int n = 0; if (eng::TreeDeleteDone(&n)) { char t[120]; snprintf(t, sizeof(t), T(" Деревьев снесено: %d."), n); g_delNote += t; g_delStage = 4; g_delTrees.clear(); }
    } else if (g_delStage == 4) {
        if (!lines) { DelFinish(); return; }
        V3 mn{ 1e9f, 0, 1e9f }, mx{ -1e9f, 0, -1e9f };
        for (auto& p : g_del.pts) { mn.x = std::min(mn.x, p.x); mn.z = std::min(mn.z, p.z); mx.x = std::max(mx.x, p.x); mx.z = std::max(mx.z, p.z); }
        for (float z = mn.z; z < mx.z; z += 80) for (float x = mn.x; x < mx.x; x += 80) {
            bool any = false; for (auto& q : g_delLinePts) if (q.x >= x - 8 && q.x < x + 88 && q.z >= z - 8 && q.z < z + 88) { any = true; break; }
            if (any) g_delTiles.push_back({ x, z, x + 80, z + 80 });      // only tiles with a line in them (or within 8 m)
        }
        g_delTile = 0; g_delStage = 5;
        Log("delete: lines in %d tiles of 80 m", (int)g_delTiles.size());
    } else if (g_delStage == 5) {          // next tile: lanes, then the view over it
        for (; g_delTile < g_delTiles.size(); ++g_delTile) { auto& t = g_delTiles[g_delTile]; DelLanes(g_delJob, t[0], t[1], t[2], t[3]); if (!g_delJob.pos.empty()) break; }
        if (g_delTile >= g_delTiles.size()) { DelFinish(); return; }
        auto& t = g_delTiles[g_delTile]; ViewGoTo((t[0] + t[2]) / 2, (t[1] + t[3]) / 2);     // the view centre (ground under the screen middle), not the camera eye
        g_delWait = 0; g_delRaise = 0; g_delAim = 0; g_delStage = 6;
    } else if (g_delStage == 6) {          // the view settles; the tile must be all on the screen
        if (++g_delWait < 40) return;
        { auto& t = g_delTiles[g_delTile]; V3 c; float gx = (t[0] + t[2]) / 2, gz = (t[1] + t[3]) / 2;
          if (g_delAim < 4 && (!ViewCentre(c) || hypotf(c.x - gx, c.z - gz) > 8)) { ++g_delAim; ViewGoTo(gx, gz); g_delWait = 0; return; } }     // not centred yet: aim again
        if (DelOnScreen(g_delJob)) {
            eng::DebugSetTool("terrain_demolish");
            ImVec2 d = ImGui::GetIO().DisplaySize; eng::StartScript(g_delJob.pos, g_delJob.action, g_delJob.frames, d.x, d.y);
            g_delStage = 7; Log("delete: tile %d of %d, %d lanes, %d steps", (int)g_delTile + 1, (int)g_delTiles.size(), g_delJob.lines, (int)g_delJob.pos.size());
        } else if (g_delRaise < 3) { eng::MoveCamera(0, 80, 0); ++g_delRaise; g_delWait = 0; }
        else { ++g_delSkipped; ++g_delTile; g_delStage = 5; Log("delete: tile %d not on the screen, skipped", (int)g_delTile); }
    } else if (g_delStage == 7 && !eng::ScriptActive()) { ++g_delSwept; ++g_delTile; g_delStage = 5; }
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
            g_delPending = true; g_delRunAt = GetTickCount(); g_delScanT = 0;
        }
    }
}

void DeleteWindow() {
    ImGui::SetNextWindowSize(ImVec2(470, 420), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(760, 140), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(T("Удаление##dp_delete"), &g_delOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; } WrapText(); TitleVersion(false);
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
    ImGui::TextDisabled("%s", T("Деревья сносятся сразу. Дороги и сети — кистью игры «Снос»: мод сам ведёт камеру по зоне частями по 80 м и проводит мышью; не трогайте мышь, Esc — остановить."));
    ImGui::BeginDisabled(g_delStage != 0 || eng::InstantBusy() || !(g_delWantB || g_delWantLines || g_delWantTrees));
    if (ImGui::Button(T("Удалить всё в зоне…"), ImVec2(-FLT_MIN, 0))) ImGui::OpenPopup("##delconfirm");
    ImGui::EndDisabled();
    if (ImGui::BeginPopupModal("##delconfirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        ImGui::TextUnformatted(T("Снести всё отмеченное в зоне? Вернуть нельзя."));
        if (ImGui::Button(T("Да, снести"), ImVec2(160, 0))) { g_delPending = true; g_delRunAt = GetTickCount(); g_delScanT = 0; ImGui::CloseCurrentPopup(); }
        ImGui::SameLine(); if (ImGui::Button(T("Отмена"), ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (g_delStage != 0 || g_delPending) ImGui::TextColored(ImVec4(0.6f, 0.2f, 0.1f, 1), "%s", T("Сносится…"));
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

// ===== Demolition (user, 2026-12-01: "a delete item in the menu - mark a zone (rectangle, polygon, brush), press delete,
// confirm, and everything in it goes: trees, houses, roads") =====
// Included into ui.cpp after zone.inl (uses its network list kZoneNets, ZoneInside-style test and the area picker).
//
// How the game removes things (in game 2026-12-01, sandbox without limits):
// - a building or a construction site: the call behind the script command Building_Demolish (11012),
//   exe 0x181190(G, building, 1, 1, 0, 0, 0) - the mod's build job kind 15; the kiosk site was gone at once;
// - roads, footpaths, rails, wires: the game's own demolition calls (update type 101 + commit on every network manager at points
//   2 m apart along each piece, see gx::DemolishBrush in engine.cpp) - no mouse, no camera; trees: the forest editor, at once.

bool g_delOpen = false, g_pickDel = false;
static ZoneArea g_del;
static std::vector<eng::ZoneBld> g_delB;
static int g_delNets[4] = {};                 // pieces in the zone: roads, footpaths, rails, other lines
static std::vector<std::pair<V3, V3>> g_delPipeSeg;   // pipe stretches in the zone: the brush does not touch pipes, the game's cancel tools do
static std::vector<V3> g_delTrees, g_delLinePts; static std::vector<int> g_delLineMgr;   // trees; points of the lines in the zone (which tiles to sweep)
static bool g_delWantB = true, g_delWantLines = true, g_delWantTrees = true;
static DWORD g_delScanT = 0; static float g_delStep = 2.0f;      // spacing of the demolition points along a piece, m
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
static void DelScan(bool withTrees = true) {
    std::vector<eng::ZoneBld> all; eng::ZoneScan(all);
    g_delB.clear(); for (auto& b : all) if (DelInside(b.pos)) g_delB.push_back(b);
    for (int& n : g_delNets) n = 0; g_delLinePts.clear(); g_delLineMgr.clear(); g_delPipeSeg.clear();
    for (int k = 0; k < kZoneNetN; ++k) {
        std::vector<eng::NetPiece> P; std::vector<eng::NetNode> N; eng::ListNetPieces(kZoneNets[k].mgr, P, N);
        int slot = kZoneNets[k].mgr == 0xf7a0 ? 0 : kZoneNets[k].mgr == 0xf968 ? 1 : kZoneNets[k].mgr == 0xf908 ? 2 : 3;
        for (auto& pc : P) { bool in = false; V3 fa{}, fb{}; const bool pipe = kZoneNets[k].mgr == 0xfaf0;     // points every 8 m along the piece (a straight piece has few of its own)
            for (size_t i = 0; i + 1 < pc.pts.size(); ++i) { const V3 &a = pc.pts[i], &c = pc.pts[i + 1]; int n = std::max(1, (int)(hypotf(c.x - a.x, c.z - a.z) / g_delStep));
                for (int q = 0; q <= n; ++q) { V3 p{ a.x + (c.x - a.x) * q / n, 0, a.z + (c.z - a.z) * q / n }; if (DelInside(p)) { if (!in) { ++g_delNets[slot]; fa = p; } in = true; fb = p; if (!pipe) { g_delLinePts.push_back(p); g_delLineMgr.push_back(kZoneNets[k].mgr); } } }
            } if (in && pipe) g_delPipeSeg.push_back({ fa, fb }); }
    }
    if (!withTrees) return;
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

// The run (all in one queue, no mouse, no camera): buildings (the game's demolish call), trees (forest editor) and the demolition
// calls on every piece of every network of the zone go at once; then the zone is looked at every second and what is still there
// gets another, denser pass as soon as the count stops falling (the game finishes marked pieces by itself in a few seconds).
static bool g_delWasPaused = false;     // the game was on pause when the run began: the game's demolition queue only runs in game time
static DWORD g_delPassT = 0;     // a new call on a piece the game is already pulling down restarts that demolition: passes are spaced
static bool g_delRetryB = false; static int g_delBPrev = 0, g_delBStab = 0, g_delBTry = 0;
static DWORD g_delRunT = 0;      // when the run started (a hard stop)
static std::map<uintptr_t, int> g_delBCalls; static int g_delBNeed = 0; static DWORD g_delBCallT = 0;     // demolition calls per building; unstarted buildings that may be called again
// the building's state int (+0xe04): 0 intact, 1 coming down (set a frame or two after the game took the call)
static int DelBState(uintptr_t p) { int v = -1; __try { v = *(int*)(p + 0xe04); } __except (EXCEPTION_EXECUTE_HANDLER) { v = -1; } return v; }
static bool DelBDone() { return !g_delWantB || g_delB.empty() || g_delBStab >= 180; }     // buildings: gone, or none went for 3 minutes (the game takes the houses with people in only a few at a time: the rest are called again until it does)
// the roads, paths and pipes go only after the buildings of the zone (the game crashed twice, 2026-12-07, when pieces were freed while houses still stood:
// their connection records point into the freed pieces); the buildings are given up after 3 minutes without one going
static int g_delSpeed0 = 0; static bool g_delBoosted = false;      // the game speed before the run (the run runs the game faster: the houses with people in go one after another)
static bool g_delBFirstDone = false, g_delBGiveUp = false, g_delLinesStarted = false;
static bool DelLinesOk() { return !g_delWantB || g_delB.empty() || g_delBGiveUp; }
static int g_delPassLeft = 1 << 30;      // pieces left when the last pass started: a pass that changed nothing means the game keeps them (map's own roads and pipes cannot be pulled down)
static int g_delBest = 0, g_delStable = 0, g_delZero = 0, g_delB0 = 0; static DWORD g_delPollT = 0; static bool g_delTreeWait = false;
static int DelLeft() { return (g_delWantB ? (int)g_delB.size() : 0) + (g_delWantLines ? g_delNets[0] + g_delNets[1] + g_delNets[2] + g_delNets[3] : 0); }
static void DelQueuePass() {
    std::vector<eng::InstantJob> jobs; std::set<std::pair<int, int>> seen;
    if (g_delWantB && ((g_delPass == 0 && !g_delBFirstDone) || g_delRetryB)) { g_delBFirstDone = true; int cnt = 0; for (auto& b : g_delB) {     // a second call on a building that is being pulled down restarts it: only on ones the game has not started
        if (g_delRetryB && (DelBState(b.ptr) != 0 || g_delBCalls[b.ptr] >= 1000)) continue;
        if (g_delRetryB) eng::KillResidents(b.ptr);      // people still in (new ones moved in): out again, then the call
        ++cnt; ++g_delBCalls[b.ptr]; eng::InstantJob j; j.kind = 15; j.a = b.pos; j.type = b.id; j.ptr = b.ptr; jobs.push_back(j); } }
    int nb = (int)jobs.size();
    const bool linesNow = g_delWantLines && DelLinesOk();
    if (linesNow) for (size_t i = 0; i < g_delLinePts.size(); ++i) { const V3& q = g_delLinePts[i];
        if (!seen.insert({ (int)(q.x / (g_delStep * 0.7f)) * 16 + (g_delLineMgr[i] & 15), (int)(q.z / (g_delStep * 0.7f)) }).second) continue;
        eng::InstantJob j; j.kind = 16; j.mgr = g_delLineMgr[i]; j.a = q; jobs.push_back(j); }
    if (linesNow) for (auto& sg : g_delPipeSeg) { eng::InstantJob j; j.kind = 21; j.mgr = 0xfaf0; j.a = sg.first; j.b = sg.second; jobs.push_back(j); }
    eng::QueueInstant(jobs);
    Log("delete: pass %d: %d buildings, %d demolition points (step %.1f m) queued", g_delPass + 1, nb, (int)jobs.size() - nb, g_delStep);
}
static void DelRun() {
    g_delPass = 0; g_delStep = 5.0f; g_delNote.clear();
    g_delWasPaused = eng::GamePaused(); if (g_delWasPaused) eng::TogglePause();
    g_delSpeed0 = 0; g_delBoosted = false;      // the pieces and buildings marked for demolition vanish only while the game runs
    DelScan(false);                 // the points at the first step
    g_delB0 = g_delWantB ? (int)g_delB.size() : 0;
    if (g_delWantTrees && !g_delTrees.empty()) {
        std::vector<std::pair<V3, V3>> bx;
        for (auto& tr : g_delTrees) bx.push_back({ { tr.x - 1.6f, 0, tr.z - 1.6f }, { tr.x + 1.6f, 0, tr.z + 1.6f } });
        eng::RequestTreeDelete(bx); g_delTreeWait = true;
    }
    g_delLinesStarted = DelLinesOk(); DelQueuePass(); g_delPassT = GetTickCount();
    g_delBPrev = 1 << 30; g_delBStab = 0; g_delBTry = 0; g_delRunT = GetTickCount(); g_delBCalls.clear(); g_delBNeed = 0; g_delBCallT = GetTickCount(); g_delBFirstDone = false; g_delBGiveUp = false;
    g_delStage = 8; g_delPollT = GetTickCount(); g_delPassLeft = 1 << 30; g_delBest = 1 << 30; g_delStable = 0; g_delZero = 0;
}
static void DelFinish() {
    eng::DebugSetTool("");
    if (g_delSpeed0 > 0 && eng::GameSpeed() > g_delSpeed0) eng::SetGameSpeed(g_delSpeed0);
    g_delSpeed0 = 0;
    // back to the pause the player had - but not while buildings are still coming down: they are pulled down in game time, a pause freezes them half way (the 'demolition suspended' sites)
    if (g_delWasPaused && !eng::GamePaused() && g_delB.empty()) eng::TogglePause();
    g_delWasPaused = false;
    g_delStage = 0; g_delScanT = 0;
    int lines = g_delNets[0] + g_delNets[1] + g_delNets[2] + g_delNets[3];
    char t[200];
    if (g_delWantB) { snprintf(t, sizeof(t), T("Снесено зданий: %d из %d."), g_delB0 - (int)g_delB.size(), g_delB0); g_delNote = std::string(t) + g_delNote; }
    if (g_delWantLines) { snprintf(t, sizeof(t), T(" Дороги и сети: сносились вызовами игры, осталось кусков %d."), lines); g_delNote += t; }
    Log("delete: done after %d passes, %d buildings and %d pieces left", g_delPass + 1, (int)g_delB.size(), lines);
    { int k = 0; for (auto& b : g_delB) if (k++ < 12) Log("delete: left building %s at %.0f %.0f site %d residents %d", b.id.c_str(), b.pos.x, b.pos.z, (int)b.site, b.liveAll); }
    for (int k = 0; k < kZoneNetN && lines > 0; ++k) {     // which pieces stayed (to learn why)
        std::vector<eng::NetPiece> P; std::vector<eng::NetNode> N; eng::ListNetPieces(kZoneNets[k].mgr, P, N);
        for (auto& pc : P) { bool in = false; for (auto& q : pc.pts) if (DelInside(q)) in = true;
            if (in && pc.pts.size() >= 2) Log("delete: left mgr 0x%x piece %d pts %.1f %.1f -> %.1f %.1f", kZoneNets[k].mgr, (int)pc.pts.size(), pc.pts.front().x, pc.pts.front().z, pc.pts.back().x, pc.pts.back().z); }
    }
}
void DeleteTick() {
    if (g_delPending) {        // the run waits for the tree count of the zone (asked of the forest, comes a frame later)
        if (GetTickCount() - g_delScanT > 400) { g_delScanT = GetTickCount(); DelScan(); }
        if (!g_delWantTrees || !g_delTrees.empty() || GetTickCount() - g_delRunAt > 4000) { g_delPending = false; DelRun(); }
        return;
    }
    if (g_delStage == 8 && g_delWantB) for (auto& b : g_delB) eng::FinishDemolition(b.ptr);      // every frame: a building the game took goes at once (progress 0), no game time needed
    if (g_delStage == 8 && !eng::InstantBusy()) {
        if (g_delTreeWait) { int n = 0; if (eng::TreeDeleteDone(&n)) { char t[120]; snprintf(t, sizeof(t), T(" Деревьев снесено: %d."), n); g_delNote += t; g_delTreeWait = false; g_delTrees.clear(); } else return; }
        if (GetTickCount() - g_delPollT < 1000) return;
        g_delPollT = GetTickCount(); DelScan(false);
        if (!g_delBoosted) { int sp = eng::GameSpeed(); if (sp > 0) { g_delSpeed0 = sp; if (sp < 3) eng::SetGameSpeed(3); g_delBoosted = true; } }      // once the game runs
        int left = DelLeft();
        { int bl = g_delWantB ? (int)g_delB.size() : 0;      // buildings that stay although called once: again (not while the game is still pulling them down)
          bool freed = bl < g_delBPrev && g_delBPrev != (1 << 30);      // a building went: the streets and paths that were tied to it can go now
          if (bl > 0 && bl < g_delBPrev) { g_delBPrev = bl; g_delBStab = 0; } else if (bl > 0) ++g_delBStab;
          if (bl == 0) g_delBPrev = 0; else if (freed) {}
          if (!DelLinesOk() && DelBDone()) { g_delBGiveUp = true; Log("delete: %d buildings left alone, going on with the roads", bl); }
          if (freed && DelLinesOk() && g_delNets[0] + g_delNets[1] + g_delNets[2] + g_delNets[3] > 0 && g_delPass < 40 && GetTickCount() - g_delPassT > 3000) { g_delPassT = GetTickCount(); ++g_delPass; g_delStep = 1.2f; DelScan(false); DelQueuePass(); g_delBest = 1 << 30; g_delStable = 0; return; }
          g_delBNeed = 0; if (g_delWantB) for (auto& b : g_delB) if (DelBState(b.ptr) == 0 && g_delBCalls[b.ptr] < 1000) ++g_delBNeed;
          if (g_delBNeed > 0 && GetTickCount() - g_delBCallT > 500) { ++g_delBTry; g_delBCallT = GetTickCount(); g_delRetryB = true; DelQueuePass(); g_delRetryB = false;
              if (g_delBTry % 5 == 1) Log("delete: %d buildings still standing, %d not started: called again (round %d)", bl, g_delBNeed, g_delBTry); g_delBest = 1 << 30; g_delStable = 0; return; } }
        if (GetTickCount() - g_delRunT > 1800000) { DelFinish(); return; }      // half an hour: enough
        if (!DelLinesOk()) return;      // the buildings first
        if (!g_delLinesStarted) { g_delLinesStarted = true; g_delPass = 0; g_delStep = 5.0f; g_delPassT = GetTickCount(); DelScan(false); DelQueuePass(); g_delBest = 1 << 30; g_delStable = 0; g_delPassLeft = 1 << 30; Log("delete: the buildings are gone, the roads and pipes now"); return; }
        if (left == 0) { if (++g_delZero >= 3) DelFinish(); return; }     // seven looks (7 s) in a row: the game splits pieces late
        g_delZero = 0;
        if (left < g_delBest) { g_delBest = left; g_delStable = 0; } else ++g_delStable;
        if (g_delNets[0] + g_delNets[1] + g_delNets[2] + g_delNets[3] == 0 && g_delStable >= 30 && DelBDone()) { DelFinish(); return; }     // only buildings in the game's queue are left: it takes its time
        if (g_delStable >= 4 && g_delNets[0] + g_delNets[1] + g_delNets[2] + g_delNets[3] > 0) {                  // nothing more goes by itself: another, denser pass over what is left
            const int linesNow = g_delNets[0] + g_delNets[1] + g_delNets[2] + g_delNets[3];
            if (g_delPass >= 8 && DelBDone()) { DelFinish(); return; }
            if (g_delPass >= 1 && linesNow >= g_delPassLeft && DelBDone()) { DelFinish(); return; }     // the last pass took nothing: the rest the game does not let go
            g_delPassLeft = linesNow;
            g_delPassT = GetTickCount(); ++g_delPass; g_delStep = g_delPass == 1 ? 2.5f : g_delPass == 2 ? 1.2f : 0.7f;
            DelScan(false); DelQueuePass(); g_delBest = 1 << 30; g_delStable = 0;
        }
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
            { int k = 0; for (auto& b : g_delB) if (b.liveAll > 0 && k++ < 6) Log("deltest2: inhabited %s at %.0f %.0f: %d people", b.id.c_str(), b.pos.x, b.pos.z, b.liveAll); }
            Log("deltest2: zone %.0f %.0f +-%.0f: %d buildings, roads %d, footpaths %d, rails %d, other %d", x, z, h, (int)g_delB.size(), g_delNets[0], g_delNets[1], g_delNets[2], g_delNets[3]);
            if (!wb && !wl && !wt) {     // only look: which pieces are in the zone
                for (int k = 0; k < kZoneNetN; ++k) {     // joins of the lines in the zone: joints, loose ends, the sharpest kink
                    std::vector<eng::NetPiece> P; std::vector<eng::NetNode> N; eng::ListNetPieces(kZoneNets[k].mgr, P, N);
                    std::map<unsigned long long, std::pair<V3, std::vector<V3>>> out;
                    for (auto& pc : P) { const size_t n = pc.pts.size(); if (n < 2 || !(DelInside(pc.pts[0]) || DelInside(pc.pts[n - 1]))) continue;
                        auto dir = [](const V3& a, const V3& b) { const float l = std::max(0.01f, hypotf(b.x - a.x, b.z - a.z)); return V3{ (b.x - a.x) / l, 0, (b.z - a.z) / l }; };
                        out[pc.n1].first = pc.pts[0]; out[pc.n1].second.push_back(dir(pc.pts[0], pc.pts[1]));
                        out[pc.n2].first = pc.pts[n - 1]; out[pc.n2].second.push_back(dir(pc.pts[n - 1], pc.pts[n - 2])); }
                    if (out.empty()) continue;
                    int loose = 0; float kink = 0; std::string where; char w[32];
                    for (auto& o : out) { const auto& d = o.second.second;
                        if (d.size() == 1) { if (++loose <= 10) { snprintf(w, sizeof(w), " (%.0f %.0f)", o.second.first.x, o.second.first.z); where += w; } }
                        if (d.size() == 2) { const float c = -(d[0].x * d[1].x + d[0].z * d[1].z), a = acosf(std::clamp(c, -1.0f, 1.0f)) * 180 / kPi; kink = std::max(kink, a); if (a > 5) Log("deltest2: kink %.0f deg at %.0f %.0f", a, o.second.first.x, o.second.first.z); } }
                    Log("deltest2: joins mgr 0x%x: %d joints, %d loose ends, sharpest kink %.0f deg:%s", kZoneNets[k].mgr, (int)out.size(), loose, kink, where.c_str());
                }
                for (int k = 0; k < kZoneNetN; ++k) { std::vector<eng::NetPiece> P; std::vector<eng::NetNode> N; eng::ListNetPieces(kZoneNets[k].mgr, P, N);
                    for (auto& pc : P) { bool in = false; for (auto& q : pc.pts) if (DelInside(q)) in = true;
                        if (in && pc.pts.size() >= 2) Log("deltest2: piece mgr 0x%x type %d pts %d %.1f %.1f -> %.1f %.1f", kZoneNets[k].mgr, pc.type, (int)pc.pts.size(), pc.pts.front().x, pc.pts.front().z, pc.pts.back().x, pc.pts.back().z); } }
            } else
            { g_delPending = true; g_delRunAt = GetTickCount(); g_delScanT = 0; }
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
    ImGui::TextDisabled("%s", T("Деревья сносятся сразу. Дороги и сети — вызовами игры «Снос» без мыши; куски исчезают за несколько секунд."));
    ImGui::BeginDisabled(g_delStage != 0 || eng::InstantBusy() || !(g_delWantB || g_delWantLines || g_delWantTrees));
    if (ImGui::Button(T("Удалить всё в зоне…"), ImVec2(-FLT_MIN, 0))) ImGui::OpenPopup("##delconfirm");
    ImGui::EndDisabled();
    if (ImGui::BeginPopupModal("##delconfirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        ImGui::TextUnformatted(T("Снести всё отмеченное в зоне? Вернуть нельзя."));
        if (ImGui::Button(T("Да, снести"), ImVec2(160, 0))) { g_delPending = true; g_delRunAt = GetTickCount(); g_delScanT = 0; ImGui::CloseCurrentPopup(); }
        ImGui::SameLine(); if (ImGui::Button(T("Отмена"), ImVec2(120, 0))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (g_delStage != 0 || g_delPending) ImGui::TextColored(ImVec4(0.6f, 0.2f, 0.1f, 1), "%s  %d / %d  (%d)", T("Сносится…"), g_delWantB ? (int)g_delB.size() : 0, g_delB0, g_delNets[0] + g_delNets[1] + g_delNets[2] + g_delNets[3]);      // buildings left / at the start, pieces of roads and nets left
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

// Traffic tab of the road window (user, 2026-12-08: "a copy of the Cities: Skylines Traffic Manager" - bans per
// vehicle kind, which way lanes go, junction setup, speed limits, all seen on the map). Included in ui.cpp.
// Signs, junction modes, traffic lights and one-way streets are the game's own (it saves them and draws the 3D signs);
// turn restrictions are the mod's (traffic_game.inl). Right-hand traffic: right of (x, z) is (z, -x).
static bool g_tfPick = false, g_tfBoth = true;
static int g_tfTool = 0, g_tfSpeed = 2, g_tfBan = 0, g_tfWeight = 3, g_tfOneWay = 1, g_tfFrom = -1, g_tfDrag = -1, g_tfWho = 0, g_tfRoad = 3;
struct TfZone { std::vector<V3> line; ImU32 col; };
static std::vector<TfZone> g_tfZones;
struct TfWho { int bits; const char* name; const char* icon; };
static const TfWho kTfWho[] = { { 0, "всем", "sign_no_entry.png" }, { 1, "легковые", "sign_no_car.png" }, { 0x10, "автобусы", "sign_no_bus.png" },
                                { 0x1000, "грузовики", "sign_no_cargo.png" }, { 0x100, "сельхозтехника", "sign_no_agri.png" },
                                { 0x10000, "трамваи", "road_asphalttram" }, { 0x20000, "поезда", "icon_train.png" } };
static const int kTfWhoN = (int)(sizeof(kTfWho) / sizeof(kTfWho[0]));
static bool TfRail(int who) { return who >= 0x10000; }      // trams and trains: their own turns, on the rails only
static void* TfWhoIcon(int w) { const char* f = kTfWho[w].icon; return strncmp(f, "road_", 5) ? EdIcon(f) : Icon(f); }
static bool g_tfHasSel = false; static V3 g_tfSel{};
static std::vector<eng::TrNode> g_tfNodes;
static std::vector<eng::TurnBan> g_tfBans;
static std::vector<eng::NetPiece> g_tfOne;
static std::vector<eng::RailSignal> g_tfSigs;
static int g_tfRoadType = 1;      // kind of the road TfRoadAt found
static DWORD g_tfRead = 0; static V3 g_tfLook{};
static const ImU32 kTfColors[] = { IM_COL32(80, 220, 90, 255), IM_COL32(255, 110, 100, 255), IM_COL32(255, 205, 40, 255), IM_COL32(90, 170, 255, 255),
                                   IM_COL32(200, 100, 230, 255), IM_COL32(70, 230, 210, 255), IM_COL32(255, 150, 60, 255), IM_COL32(190, 255, 110, 255) };

struct TfBanKind { int id; const char* icon; const char* name; };
static const TfBanKind kTfBans[] = {
    { 0x14, "sign_no_motor.png", "весь моторный транспорт" }, { 0x16, "sign_no_car.png", "легковые" }, { 0x17, "sign_no_bus.png", "автобусы" },
    { 0x19, "sign_no_cargo.png", "грузовики" }, { 0x1a, "sign_no_cargo_supply.png", "грузовики, кроме снабжения" },
    { 0x1b, "sign_no_trailer.png", "с прицепом" }, { 0x1c, "sign_no_trailer_supply.png", "с прицепом, кроме снабжения" },
    { 0x18, "sign_no_agri.png", "сельхозтехника" }, { 0x15, "sign_no_pede.png", "пешеходы" }, { 0x1d, "sign_no_overtake.png", "обгон" },
};
static const int kTfWeights[] = { 5, 7, 9, 12, 15, 20, 25, 30, 35, 40 };

static std::string TfSignFile(int id, int value) {
    char b[48];
    if (id == 3) { snprintf(b, sizeof(b), "sign_max%d.png", value / 10); return b; }
    if (id == 2) { snprintf(b, sizeof(b), "sign_min%d.png", value / 10); return b; }
    if (id == 4) { int k = 0; while (k < 9 && kTfWeights[k] != value) ++k; snprintf(b, sizeof(b), "sign_weight%d.png", k); return b; }
    if (id == 1) return "sign_end.png";
    for (auto& k : kTfBans) if (k.id == id) return k.icon;
    return "sign_arrow.png";
}
static float TfWrap(float d) { while (d > 180) d -= 360; while (d <= -180) d += 360; return d; }
static V3 TfDir(int deg) { const float r = deg * 0.01745329f; return { cosf(r), 0, sinf(r) }; }
// a point at the junction: out along the road, then to the side (positive: right of the direction away from it)
static V3 TfAt(const V3& j, int deg, float out, float side) {
    const V3 d = TfDir(deg);
    V3 p{ j.x + d.x * out + d.z * side, 0, j.z + d.z * out - d.x * side };
    p.y = eng::TerrainHeight(p.x, p.z) + 0.4f; return p;
}
static bool TfProj(const V3& p, ImVec2& s);
// lanes as they lie on the road: a point s metres out along the road's own course, its outward direction
static void TfAlong(const V3& j, const eng::TrRoad& r, float s, V3& p, V3& d) {
    d = TfDir(r.deg); p = { j.x + d.x * s, j.y, j.z + d.z * s };
    if (r.line.size() < 2) { p.y = eng::TerrainHeight(p.x, p.z); return; }
    float run = 0;
    for (size_t k = 1; k < r.line.size(); ++k) {
        const V3 &a = r.line[k - 1], &b = r.line[k]; const float l = hypotf(b.x - a.x, b.z - a.z); if (l < 0.01f) continue;
        d = { (b.x - a.x) / l, 0, (b.z - a.z) / l };
        if (run + l >= s || k + 1 == r.line.size()) { const float t = std::min(1.0f, (s - run) / l); p = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t }; return; }
        run += l;
    }
}
// how far from the middle of the road the lanes run (right-hand traffic; one-way streets: their middle)
static float TfLaneOff(const eng::TrRoad& r) {
    if (r.oneway || r.type == 8) return 0;
    return r.type == 4 || r.type == 2 ? 1.75f : r.type <= 0 ? 1.3f : 1.6f;
}
// where the junction's lanes begin: past the width of the crossing roads
static float TfMouth(const eng::TrNode& n) { float w = 0; for (auto& r : n.roads) w = std::max(w, r.type == 4 || r.type == 2 ? 5.5f : 4.5f); return w + 4; }
// the entrance (in) or exit of road r: a point on its lane and the way into / out of the junction there
static V3 TfLaneEnd(const eng::TrNode& n, const eng::TrRoad& r, bool in, V3* along = nullptr) {
    V3 p, d; TfAlong(n.p, r, TfMouth(n), p, d);
    const float side = in ? -TfLaneOff(r) : TfLaneOff(r);      // right of the outward direction
    V3 q{ p.x + d.z * side, p.y + 0.4f, p.z - d.x * side };
    if (along) *along = in ? V3{ -d.x, 0, -d.z } : d;
    return q;
}
// a lane through the junction, from the end of one road's lane to the start of another's
static void TfLaneCurve(ImDrawList* dl, const eng::TrNode& n, size_t i, size_t k, ImU32 col, float w, bool rail) {
    V3 ti, to; const V3 a = TfLaneEnd(n, n.roads[i], true, &ti), b = TfLaneEnd(n, n.roads[k], false, &to);
    const float h = 0.42f * hypotf(b.x - a.x, b.z - a.z);
    const V3 c1{ a.x + ti.x * h, a.y, a.z + ti.z * h }, c2{ b.x - to.x * h, b.y, b.z - to.z * h };
    auto at = [&](float t, float off) {
        const float u = 1 - t, A = u * u * u, B = 3 * u * u * t, C = 3 * u * t * t, D = t * t * t;
        V3 p{ A * a.x + B * c1.x + C * c2.x + D * b.x, A * a.y + B * c1.y + C * c2.y + D * b.y, A * a.z + B * c1.z + C * c2.z + D * b.z };
        if (off != 0) {      // rails: two lines either side of the lane
            const float dx = 3 * (u * u * (c1.x - a.x) + 2 * u * t * (c2.x - c1.x) + t * t * (b.x - c2.x)), dz = 3 * (u * u * (c1.z - a.z) + 2 * u * t * (c2.z - c1.z) + t * t * (b.z - c2.z));
            const float l = std::max(0.01f, hypotf(dx, dz)); p.x += dz / l * off; p.z -= dx / l * off; }
        return p; };
    for (float off : rail ? std::initializer_list<float>{ -0.75f, 0.75f } : std::initializer_list<float>{ 0.0f }) {
        ImVec2 prev; bool had = false;
        for (int s = 0; s <= 24; ++s) { ImVec2 q; const bool ok = TfProj(at(s / 24.0f, off), q); if (ok && had) dl->AddLine(prev, q, col, rail ? w * 0.7f : w); prev = q; had = ok; }
    }
}
// whether road r has a lane for the kind of vehicle looked at: rails only on roads with tram tracks
static bool TfHasLane(const eng::TrRoad& r) { return !TfRail(kTfWho[g_tfWho].bits) || r.type == 4; }
static bool TfRule(const V3& j, int from, int to, int who) {
    for (auto& b : g_tfBans) if (b.who == who && fabsf(b.x - j.x) < 2 && fabsf(b.z - j.z) < 2 && fabsf(TfWrap((float)(b.from - from))) <= 20 && fabsf(TfWrap((float)(b.to - to))) <= 20) return true;
    return false;
}
// closed to the kind of vehicle being looked at (a ban for everyone closes it to each)
static bool TfBanned(const V3& j, int from, int to) { const int w = kTfWho[g_tfWho].bits; return (!TfRail(w) && TfRule(j, from, to, 0)) || (w && TfRule(j, from, to, w)); }
static void TfToggle(const V3& j, int from, int to) {
    const int who = kTfWho[g_tfWho].bits;
    if (who && !TfRail(who) && TfRule(j, from, to, 0)) return;          // closed to everyone: lift that first
    eng::TurnSet({ j.x, j.z, from, to, who }, !TfRule(j, from, to, who)); g_tfRead = 0;
}
static const eng::TrNode* TfJunction() {
    if (!g_tfHasSel) return nullptr;
    for (auto& n : g_tfNodes) if (n.roads.size() >= 3 && hypotf(n.p.x - g_tfSel.x, n.p.z - g_tfSel.z) < 2) return &n;
    return nullptr;
}
static const char* TfWay(int from, int to) {
    const float rel = TfWrap((float)(to - from - 180));
    return fabsf(rel) < 35 ? T("прямо") : rel > 0 ? T("налево") : T("направо");
}

// ---- what is drawn on the map --------------------------------------------------------------------------------------
static bool TfProj(const V3& p, ImVec2& s) {
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    return eng::WorldToScreen(p, ds.x, ds.y, s.x, s.y) && s.x > -100 && s.y > -100 && s.x < ds.x + 100 && s.y < ds.y + 100;
}
static void TfPoly(ImDrawList* dl, const V3* p, int n, ImU32 col) {
    ImVec2 s[8]; for (int k = 0; k < n; ++k) if (!TfProj(p[k], s[k])) return;
    dl->AddConvexPolyFilled(s, n, col);
}
// a painted lane arrow: the shaft towards the junction and a head for every way still allowed
static void TfLaneArrow(ImDrawList* dl, const V3& j, const eng::TrNode& n, size_t from) {
    const int fd = n.roads[from].deg;
    bool left = false, ahead = false, right = false;
    for (size_t i = 0; i < n.roads.size(); ++i) {
        if (i == from || n.roads[i].oneway == 2 || TfRule(j, fd, n.roads[i].deg, 0)) continue;
        const float rel = TfWrap((float)(n.roads[i].deg - fd - 180));
        (fabsf(rel) < 35 ? ahead : rel > 0 ? left : right) = true;
    }
    {   int k = 0;
        for (int w = 1; w < kTfWhoN; ++w) {
            bool has = false; for (size_t i = 0; i < n.roads.size(); ++i) has = has || (i != from && TfRule(j, fd, n.roads[i].deg, kTfWho[w].bits));
            if (!has) continue;
            V3 o, d; TfAlong(j, n.roads[from], TfMouth(n) + 17.0f + 4.0f * k++, o, d);
            ImVec2 p; const float sd = -TfLaneOff(n.roads[from]) - 4.0f; V3 at{ o.x + d.z * sd, o.y + 1, o.z - d.x * sd };
            if (TfProj(at, p)) if (void* t = TfWhoIcon(w)) dl->AddImage((ImTextureID)(intptr_t)t, ImVec2(p.x - 12, p.y - 12), ImVec2(p.x + 12, p.y + 12));
        } }
    // local frame on the entering lane, following the road's course: f forwards (towards the junction), r to the right of travel
    const float side = -TfLaneOff(n.roads[from]), base = TfMouth(n) + 8.0f;
    V3 o, d; TfAlong(j, n.roads[from], base, o, d);
    auto at = [&](float f, float r) { const float sd = side - r; V3 p{ o.x - d.x * f + d.z * sd, 0, o.z - d.z * f - d.x * sd }; p.y = o.y + 0.4f; return p; };
    auto quad = [&](float f0, float r0, float f1, float r1, float w) {
        const float dx = f1 - f0, dr = r1 - r0, l = std::max(0.01f, hypotf(dx, dr)), nf = -dr / l * w, nr = dx / l * w;
        const V3 q[4] = { at(f0 + nf, r0 + nr), at(f1 + nf, r1 + nr), at(f1 - nf, r1 - nr), at(f0 - nf, r0 - nr) };
        TfPoly(dl, q, 4, IM_COL32(245, 245, 245, 230)); };
    auto head = [&](float f, float r, float df, float dr) {
        const V3 q[3] = { at(f + df * 1.6f, r + dr * 1.6f), at(f - dr * 0.9f, r + df * 0.9f), at(f + dr * 0.9f, r - df * 0.9f) };
        TfPoly(dl, q, 3, IM_COL32(245, 245, 245, 230)); };
    if (!left && !ahead && !right) {      // no way on: a bar across the lane
        quad(0, -1.6f, 0, 1.6f, 0.35f); return; }
    quad(-8, 0, -1, 0, 0.28f);
    if (ahead) { quad(-1, 0, 2.6f, 0, 0.28f); head(2.6f, 0, 1, 0); }
    if (left)  { quad(-3, 0, -0.8f, -1.3f, 0.28f); head(-0.8f, -1.3f, 0.45f, -0.9f); }
    if (right) { quad(-3, 0, -0.8f, 1.3f, 0.28f); head(-0.8f, 1.3f, 0.45f, 0.9f); }
}
static void TfIcon(ImDrawList* dl, const V3& p, const char* file, float half) {
    ImVec2 s; if (!TfProj(p, s)) return;
    if (void* t = EdIcon(file)) dl->AddImage((ImTextureID)(intptr_t)t, ImVec2(s.x - half, s.y - half), ImVec2(s.x + half, s.y + half));
}
// where a sign's rule reaches: from its node on, in the driving direction, to the next junction or sign
static void TfZoneBuild(const std::vector<eng::NetPiece>& all) {
    g_tfZones.clear();
    auto same = [](const V3& a, const V3& b) { return fabsf(a.x - b.x) < 0.7f && fabsf(a.z - b.z) < 0.7f; };
    for (auto& n : g_tfNodes) {
        if (n.roads.size() != 2) continue;
        for (auto& r : n.roads) {
            if (!r.sign || r.sign == 1) continue;
            TfZone z; z.col = r.sign == 3 ? IM_COL32(250, 200, 40, 110) : r.sign == 2 ? IM_COL32(60, 140, 255, 110) : r.sign == 4 ? IM_COL32(255, 130, 30, 120) : IM_COL32(230, 45, 35, 120);
            V3 at = n.p; const eng::NetPiece* prev = nullptr; float run = 0;
            while (run < 1500) {
                const eng::NetPiece* next = nullptr; int ways = 0; bool front = true;
                for (auto& p : all) {
                    const bool f = same(p.pts.front(), at), b = same(p.pts.back(), at);
                    if (&p == prev || !(f || b)) continue;
                    if (!prev && !same(f ? p.pts.back() : p.pts.front(), r.to)) continue;   // the first step: towards the sign's neighbour
                    ++ways; next = &p; front = f;
                }
                if (ways != 1) break;
                for (size_t k = 0; k < next->pts.size(); ++k) { const V3& q = next->pts[front ? k : next->pts.size() - 1 - k];
                    if (!z.line.empty()) run += hypotf(q.x - z.line.back().x, q.z - z.line.back().z); z.line.push_back(q); }
                at = front ? next->pts.back() : next->pts.front(); prev = next;
                bool stop = false;
                for (auto& m : g_tfNodes) if (same(m.p, at)) stop = true;     // a junction or the next sign
                if (stop) break;
            }
            if (z.line.size() > 1) g_tfZones.push_back(std::move(z));
        }
    }
}
static void TfZoneDraw(ImDrawList* dl) {
    for (auto& z : g_tfZones) for (size_t k = 0; k + 1 < z.line.size(); ++k) {
        const V3 &a = z.line[k], &b = z.line[k + 1]; const float L = hypotf(b.x - a.x, b.z - a.z); if (L < 0.05f) continue;
        const float rx = (b.z - a.z) / L, rz = -(b.x - a.x) / L;      // to the right of travel: the sign's own lane
        auto at = [&](const V3& p, float s) { return V3{ p.x + rx * s, p.y + 0.35f, p.z + rz * s }; };
        const V3 q[4] = { at(a, 0.5f), at(b, 0.5f), at(b, 3.6f), at(a, 3.6f) };
        TfPoly(dl, q, 4, z.col);
        if (k + 2 == z.line.size()) { const V3 e[4] = { at(b, 0.2f), at(b, 4.0f), { at(b, 4.0f).x - (b.x - a.x) / L * 1.2f, b.y + 0.35f, at(b, 4.0f).z - (b.z - a.z) / L * 1.2f }, { at(b, 0.2f).x - (b.x - a.x) / L * 1.2f, b.y + 0.35f, at(b, 0.2f).z - (b.z - a.z) / L * 1.2f } };
            TfPoly(dl, e, 4, z.col | IM_COL32(0, 0, 0, 255)); }
    }
}
static void TfRefresh() {
    if (GetTickCount() - g_tfRead < 500) return;
    g_tfRead = GetTickCount();
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    V3 hit; if (eng::ScreenToTerrain(ds.x / 2, ds.y / 2, ds.x, ds.y, hit)) g_tfLook = hit;
    eng::TurnList(g_tfBans); eng::SignalList(g_tfSigs);
    const bool shown = g_infOpen && g_trafficTab;
    g_tfNodes.clear(); g_tfOne.clear();
    if (!shown && g_tfBans.empty() && g_tfSigs.empty()) return;
    eng::TrafficList(g_tfLook, 900, g_tfNodes);
    g_tfZones.clear();
    if (shown) { std::vector<eng::NetNode> nn; std::vector<eng::NetPiece> all; eng::ListNetPieces(0xf7a0, all, nn);
        TfZoneBuild(all);
        for (auto& p : all) if ((p.oneway == 1 || p.oneway == 2) && hypotf(p.pts[0].x - g_tfLook.x, p.pts[0].z - g_tfLook.z) < 900) g_tfOne.push_back(std::move(p)); }
}
static void TfBoulevard(const V3& click);
static void TfDraw() {
    if (!eng::TrafficOk()) return;
    {   // test: DistrictPlanner.trblvd "x z" - the street beside that point into a boulevard on that side
        static DWORD t = 0; if (GetTickCount() - t > 500) { t = GetTickCount();
            std::wstring fn = GameDir() + L"DistrictPlanner.trblvd"; FILE* f = _wfopen(fn.c_str(), L"r");
            if (f) { V3 p{}; const bool got = fscanf(f, "%f %f", &p.x, &p.z) == 2; fclose(f); if (DeleteFileW(fn.c_str()) && got) TfBoulevard(p); }
            // test: DistrictPlanner.trsel "x z who [from]" - the junction tool on that junction, for kTfWho[who], one entrance shown
            fn = GameDir() + L"DistrictPlanner.trsel"; f = _wfopen(fn.c_str(), L"r");
            if (f) { V3 p{}; int w = 0, fr = -1; const int got = fscanf(f, "%f %f %d %d", &p.x, &p.z, &w, &fr); fclose(f);
                if (DeleteFileW(fn.c_str()) && got >= 2) { g_tfPick = true; g_tfTool = 0; g_tfSel = p; g_tfHasSel = true; g_tfWho = std::clamp(w, 0, kTfWhoN - 1); g_tfFrom = fr; g_tfRead = 0; } } } }
    TfRefresh();
    if (eng::GameWindows() > 0) return;      // not across the game's own dialogs (lane arrows lay over "Save as")
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const bool shown = g_infOpen && g_trafficTab;
    // not over the game's own bars at the screen's edges (an arrow lay across the bottom toolbar)
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    struct Clip { ImDrawList* d; Clip(ImDrawList* d, ImVec2 a, ImVec2 b) : d(d) { d->PushClipRect(a, b, true); } ~Clip() { d->PopClipRect(); } }
        clip(dl, ImVec2(ds.x * 0.034f, ds.y * 0.06f), ImVec2(ds.x * 0.945f, ds.y * 0.94f));
    // lane arrows stay on the roads of every junction with a restriction, the tab open or not
    for (auto& n : g_tfNodes) {
        if (n.roads.size() < 3) continue;
        bool any = shown && g_tfHasSel && hypotf(n.p.x - g_tfSel.x, n.p.z - g_tfSel.z) < 2;
        for (auto& b : g_tfBans) any = any || (fabsf(b.x - n.p.x) < 2 && fabsf(b.z - n.p.z) < 2);
        if (any && g_tfArrows) for (size_t i = 0; i < n.roads.size(); ++i) if (n.roads[i].oneway != 1) TfLaneArrow(dl, n.p, n, i);
    }
    for (auto& s : g_tfSigs) {
        if (s.lane.empty()) continue;
        V3 up = s.lane[0]; up.y += 5;
        TfIcon(dl, up, s.busy ? "sign_semaphore_red.png" : "sign_semaphore_green.png", 15);
        if (!shown) continue;
        const ImU32 col = s.busy ? IM_COL32(230, 60, 50, 200) : IM_COL32(70, 210, 90, 200);
        ImVec2 prev; bool had = false;
        for (auto p : s.lane) { p.y += 0.5f; ImVec2 q; const bool ok = TfProj(p, q); if (ok && had) dl->AddLine(prev, q, col, 5); prev = q; had = ok; }
        ImVec2 a; if (TfProj(s.lane[0], a)) dl->AddCircleFilled(a, 6, col);
    }
    if (!shown) return;
    TfZoneDraw(dl);
    for (auto& n : g_tfNodes) {
        V3 up = n.p; up.y += 6;
        if (n.roads.size() >= 3) {
            ImVec2 s; if (TfProj(n.p, s)) dl->AddCircle(s, 13, IM_COL32(255, 140, 40, 255), 0, 3);
            if (n.cross >= 0) TfIcon(dl, up, n.cross == 2 ? "sign_icon_cross_signal.png" : n.cross == 1 ? "sign_icon_cross_signs.png" : "sign_icon_cross_none.png", 15);
        } else for (auto& r : n.roads) if (r.sign) {     // the sign for drivers going from this node along r
            const V3 at = TfAt(n.p, r.deg, 3, 5); V3 q = at; q.y += 5;
            TfIcon(dl, q, TfSignFile(r.sign, r.value).c_str(), 17);
            ImVec2 a, b; if (TfProj(at, a) && TfProj(TfAt(n.p, r.deg, 10, 5), b)) { dl->AddLine(a, b, IM_COL32(255, 255, 255, 220), 3); dl->AddCircleFilled(b, 5, IM_COL32(255, 255, 255, 220)); }
        }
    }
    for (auto& p : g_tfOne) {       // one-way streets: chevrons in the driving direction
        float run = 0;
        for (size_t k = 0; k + 1 < p.pts.size(); ++k) {
            V3 a = p.pts[p.oneway == 1 ? k : p.pts.size() - 1 - k], b = p.pts[p.oneway == 1 ? k + 1 : p.pts.size() - 2 - k];
            const float L = hypotf(b.x - a.x, b.z - a.z); if (L < 0.5f) continue;
            run += L; if (run < 18) continue; run = 0;
            const float ux = (b.x - a.x) / L, uz = (b.z - a.z) / L;
            const V3 q[3] = { { b.x + ux * 2.5f, b.y + 0.4f, b.z + uz * 2.5f }, { b.x - uz * 1.6f, b.y + 0.4f, b.z + ux * 1.6f }, { b.x + uz * 1.6f, b.y + 0.4f, b.z - ux * 1.6f } };
            TfPoly(dl, q, 3, IM_COL32(70, 150, 255, 230));
        }
    }
    // the chosen junction: a dot at every entrance, curves to every exit (as in the picture), crossed out where banned
    if (const eng::TrNode* n = TfJunction()) {
        const bool rail = TfRail(kTfWho[g_tfWho].bits);
        for (size_t i = 0; i < n->roads.size(); ++i) {
            const auto& in = n->roads[i]; if (in.oneway == 1 || !TfHasLane(in)) continue;
            const ImU32 col = kTfColors[i % 8];
            const V3 a = TfLaneEnd(*n, in, true);
            ImVec2 s; if (TfProj(a, s)) { dl->AddCircleFilled(s, (int)i == g_tfFrom ? 13.0f : 10.0f, col); char t[8]; snprintf(t, sizeof(t), "%d", (int)i + 1);
                dl->AddText(ImVec2(s.x - 4, s.y - 8), IM_COL32(20, 20, 20, 255), t); }
            if (g_tfFrom >= 0 && (int)i != g_tfFrom) continue;
            for (size_t k = 0; k < n->roads.size(); ++k) {
                const auto& out = n->roads[k]; if (k == i || out.oneway == 2 || !TfHasLane(out)) continue;
                const V3 b = TfLaneEnd(*n, out, false);
                const bool no = TfBanned(n->p, in.deg, out.deg);
                if (!no) TfLaneCurve(dl, *n, i, k, col, g_tfFrom >= 0 ? 4.0f : 2.5f, rail);
                ImVec2 e; if (g_tfFrom >= 0 && TfProj(b, e)) {
                    dl->AddCircle(e, 10, col, 0, 3);
                    if (no) { dl->AddLine(ImVec2(e.x - 7, e.y - 7), ImVec2(e.x + 7, e.y + 7), IM_COL32(230, 40, 30, 255), 4); dl->AddLine(ImVec2(e.x - 7, e.y + 7), ImVec2(e.x + 7, e.y - 7), IM_COL32(230, 40, 30, 255), 4); }
                }
            }
        }
    }
}

// ---- a standing street into a boulevard ------------------------------------------------------------------------------
// The clicked side gets a second carriageway at the parallel distance, both become one-way (right-hand traffic), a
// railway may go between. The new carriageway's ends start on the crossing road where one passes (a road piece may
// begin on the middle of a road, not end there); where none does, it is linked back to the old street's end.
static bool TfStreet(const V3& at, std::vector<V3>& line) {
    std::vector<eng::NetPiece> P; std::vector<eng::NetNode> N; eng::ListNetPieces(0xf7a0, P, N);
    auto same = [](const V3& a, const V3& b) { return fabsf(a.x - b.x) < 0.7f && fabsf(a.z - b.z) < 0.7f; };
    const eng::NetPiece* first = nullptr; float best = 12;
    for (auto& e : P) for (auto& q : e.pts) { const float d = hypotf(q.x - at.x, q.z - at.z); if (d < best) { best = d; first = &e; } }
    if (!first) return false;
    line = first->pts;
    std::vector<const eng::NetPiece*> used{ first };
    for (int end = 0; end < 2; ++end) {
        for (int k = 0; k < 100; ++k) {
            const V3 e = end ? line.back() : line.front();
            const eng::NetPiece* next = nullptr; int ways = 0; bool front = true, taken = false;
            for (auto& p : P) {
                const bool f = same(p.pts.front(), e), b = same(p.pts.back(), e);
                if (!(f || b)) continue;
                if (std::find(used.begin(), used.end(), &p) != used.end()) continue;
                ++ways; next = &p; front = f;
            }
            if (ways != 1 || taken) break;
            used.push_back(next);
            std::vector<V3> add = next->pts; if (!front) std::reverse(add.begin(), add.end());   // from e onwards
            if (end) line.insert(line.end(), add.begin() + 1, add.end());
            else { std::reverse(add.begin(), add.end()); line.insert(line.begin(), add.begin(), add.end() - 1); }
        }
    }
    return line.size() > 1;
}
// the corners that matter: points off the straight by more than 1.5 m
static void TfSimplify(const std::vector<V3>& in, size_t a, size_t b, std::vector<size_t>& keep) {
    const float dx = in[b].x - in[a].x, dz = in[b].z - in[a].z, l = std::max(0.01f, hypotf(dx, dz));
    float worst = 1.5f; size_t at = a;
    for (size_t i = a + 1; i < b; ++i) { const float d = fabsf((in[i].x - in[a].x) * dz - (in[i].z - in[a].z) * dx) / l; if (d > worst) { worst = d; at = i; } }
    if (at == a) { keep.push_back(b); return; }
    TfSimplify(in, a, at, keep); TfSimplify(in, at, b, keep);
}
static bool TfRoadUnder(const V3& p) {
    std::vector<std::vector<V3>> L; eng::ListNetLines(0xf7a0, L);
    for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) {
        const float dx = l[k + 1].x - l[k].x, dz = l[k + 1].z - l[k].z, l2 = std::max(0.01f, dx * dx + dz * dz);
        const float t = std::clamp(((p.x - l[k].x) * dx + (p.z - l[k].z) * dz) / l2, 0.0f, 1.0f);
        if (hypotf(p.x - l[k].x - dx * t, p.z - l[k].z - dz * t) < 3) return true;
    }
    return false;
}
static void TfBoulevard(const V3& click) {
    std::vector<V3> line;
    if (!TfStreet(click, line)) return;
    std::vector<size_t> keep{ 0 }; TfSimplify(line, 0, line.size() - 1, keep);
    std::vector<V3> v; for (size_t k : keep) v.push_back(line[k]);
    if (v.size() < 2) return;
    // which side of the street was clicked: +1 right of the direction v runs, -1 left
    float best = 1e9f, side = 1;
    for (size_t i = 0; i + 1 < v.size(); ++i) {
        const float dx = v[i + 1].x - v[i].x, dz = v[i + 1].z - v[i].z, l2 = std::max(0.01f, dx * dx + dz * dz);
        const float t = std::clamp(((click.x - v[i].x) * dx + (click.z - v[i].z) * dz) / l2, 0.0f, 1.0f), x = v[i].x + dx * t, z = v[i].z + dz * t;
        const float d = hypotf(click.x - x, click.z - z);
        if (d < best) { best = d; side = (click.x - x) * dz - (click.z - z) * dx >= 0 ? 1.0f : -1.0f; }
    }
    auto shifted = [&](float dist) {
        std::vector<V3> o(v.size());
        for (size_t i = 0; i < v.size(); ++i) {
            float nx = 0, nz = 0; int n = 0;
            for (int s = -1; s <= 0; ++s) { const size_t a = i + s; if (a + 1 >= v.size()) continue;
                const float dx = v[a + 1].x - v[a].x, dz = v[a + 1].z - v[a].z, l = std::max(0.01f, hypotf(dx, dz)); nx += dz / l; nz += -dx / l; ++n; }
            const float l = std::max(0.01f, hypotf(nx, nz)), grow = n == 2 ? std::min(2.0f, 2.0f / l) : 1.0f;
            o[i] = { v[i].x + side * nx / l * dist * grow, 0, v[i].z + side * nz / l * dist * grow };
            o[i].y = eng::TerrainHeight(o[i].x, o[i].z);
        }
        return o; };
    const std::vector<V3> o = shifted(g_infParallelDist), mid = shifted(g_infParallelDist / 2);
    std::vector<eng::NetPiece> P; std::vector<eng::NetNode> N; eng::ListNetPieces(0xf7a0, P, N);
    int type = 1; for (auto& e : P) for (auto& q : e.pts) if (hypotf(q.x - v[0].x, q.z - v[0].z) < 1 && e.type >= -1 && e.type < 8) type = e.type;
    const InfKind* kind = &kInfRoads[2];
    for (auto& k : kInfRoads) if (k.type == type) { kind = &k; break; }
    if (g_infKind2 >= 0) kind = &kInfRoads[g_infKind2];
    const bool startRoad = TfRoadUnder(o.front()), endRoad = TfRoadUnder(o.back());
    // right-hand traffic: the carriageway on the right of a direction drives that way
    const bool newForward = side > 0;
    std::vector<eng::InstantJob> jobs;
    auto road = [&](const V3& a, const V3& b, bool along) {      // along: a -> b runs the same way as v
        eng::InstantJob j; j.kind = 1; j.type = kind->tool; j.lineType = kind->type; j.sub = kind->sub; j.a = a; j.b = b;
        j.oneWay = along == newForward ? 1 : 2; jobs.push_back(j); };
    std::vector<V3> w = o;
    if (w.size() == 2 && startRoad && endRoad) {
        V3 m{ (w[0].x + w[1].x) / 2, 0, (w[0].z + w[1].z) / 2 }; m.y = eng::TerrainHeight(m.x, m.z); w.insert(w.begin() + 1, m); }
    const size_t last = w.size() - 1;
    // no crossing road: the new carriageway stops short and a slanted link joins it to the old end (a square one is refused)
    auto inset = [&](V3& p, const V3& to) {
        const float l = hypotf(to.x - p.x, to.z - p.z), d = std::min(2 * g_infParallelDist, l * 0.4f);
        p.x += (to.x - p.x) * d / l; p.z += (to.z - p.z) * d / l; p.y = eng::TerrainHeight(p.x, p.z); };
    if (!startRoad) inset(w[0], w[1]);
    if (!endRoad) inset(w[last], w[last - 1]);
    for (size_t i = 0; i + 1 < (endRoad ? last : w.size()); ++i) road(w[i], w[i + 1], true);
    if (endRoad) road(w[last], w[last - 1], false);     // from the crossing road back to meet the rest
    if (!startRoad) road(w[0], v.front(), false);       // no crossing road: back to the old street's end, both ways round
    if (!endRoad) road(v.back(), w[last], true);
    std::vector<V3> rail = mid;     // the track stays clear of the slanted links
    if (!startRoad) inset(rail.front(), rail[1]);
    if (!endRoad) inset(rail.back(), rail[rail.size() - 2]);
    if (g_infMidRail) for (size_t i = 0; i + 1 < mid.size(); ++i) {
        const InfKind& k = kInfRails[g_infRailKind];
        eng::InstantJob j; j.kind = 1; j.mgr = 0xf908; j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.a = rail[i]; j.b = rail[i + 1]; j.curve = i > 0;
        jobs.push_back(j);
    }
    // the old street the other way
    V3 on = v.front(), to = newForward ? v.front() : v.back();
    const size_t m = line.size() / 2; on = line[m];
    to = newForward ? line[m - 1] : line[std::min(m + 1, line.size() - 1)];
    eng::TrafficQueue({ 3, on, to, 1 });
    eng::QueueInstant(jobs);
    Log("traffic: boulevard - %d pieces beside the street %.0f %.0f .. %.0f %.0f (%s side, crossing roads at the ends %d %d)",
        (int)jobs.size(), v.front().x, v.front().z, v.back().x, v.back().z, side > 0 ? "right" : "left", (int)startRoad, (int)endRoad);
}
// ---- clicks ---------------------------------------------------------------------------------------------------------
// the road under p: a point on it and its direction there, turned the way traffic drives on p's side of the road
static bool TfRoadAt(const V3& p, V3& on, V3& ahead) {
    std::vector<eng::NetPiece> P; std::vector<eng::NetNode> N; eng::ListNetPieces(0xf7a0, P, N);
    float best = 12; bool found = false;
    for (auto& e : P) for (size_t k = 0; k + 1 < e.pts.size(); ++k) {
        const V3 &a = e.pts[k], &b = e.pts[k + 1]; const float dx = b.x - a.x, dz = b.z - a.z, l2 = dx * dx + dz * dz; if (l2 < 0.01f) continue;
        const float t = std::clamp(((p.x - a.x) * dx + (p.z - a.z) * dz) / l2, 0.0f, 1.0f), x = a.x + dx * t, z = a.z + dz * t, d = hypotf(p.x - x, p.z - z);
        if (d >= best) continue;
        best = d; found = true; const float l = sqrtf(l2); g_tfRoadType = e.type;
        float ux = dx / l, uz = dz / l;
        if ((p.x - x) * uz - (p.z - z) * ux < 0) { ux = -ux; uz = -uz; }     // p lies right of the way we drive
        on = { x, eng::TerrainHeight(x, z), z }; ahead = { x + ux * 20, 0, z + uz * 20 };
    }
    return found;
}
static void TfPicking() {
    if (!(g_infOpen && g_trafficTab && g_tfPick) || !eng::TrafficOk() || eng::GameWindows() > 0) return;
    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsMouseClicked(1)) { if (g_tfFrom >= 0) g_tfFrom = -1; else if (g_tfHasSel) g_tfHasSel = false; else g_tfPick = false; return; }
    V3 hit; if (io.WantCaptureMouse || !eng::ScreenToTerrain(io.MousePos.x, io.MousePos.y, io.DisplaySize.x, io.DisplaySize.y, hit)) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    V3 on{}, ahead{};
    const bool road = g_tfTool != 0 && g_tfTool != 4 && TfRoadAt(hit, on, ahead);
    if (road && g_tfTool == 8) {      // preview: the signal for the lane under the cursor
        ImVec2 a, b; if (TfProj(on, a) && TfProj({ ahead.x, on.y, ahead.z }, b)) dl->AddLine(a, b, IM_COL32(255, 255, 255, 230), 4);
        V3 up = on; up.y += 6; TfIcon(dl, up, g_tfRoadType == 4 ? "sign_semaphore.png" : "sign_no_entry.png", 20);
    } else if (road && g_tfTool >= 5) {
        ImVec2 s; V3 up = on; up.y += 5;
        if (TfProj(up, s)) if (void* t = Icon(kInfRoads[g_tfTool == 5 ? g_tfRoad : 3].tool)) dl->AddImage((ImTextureID)(intptr_t)t, ImVec2(s.x - 22, s.y - 22), ImVec2(s.x + 22, s.y + 22));
        if (TfProj(on, s)) dl->AddCircle(s, 14, IM_COL32(255, 255, 255, 240), 0, 4);
    } else if (road) {     // preview: the sign that a click would put up, and the way it is for
        ImVec2 a, b; if (TfProj(on, a) && TfProj({ ahead.x, on.y, ahead.z }, b)) { dl->AddLine(a, b, IM_COL32(255, 255, 255, 230), 4); dl->AddCircleFilled(b, 7, IM_COL32(255, 255, 255, 230)); }
        const std::string f = g_tfTool == 1 ? TfSignFile(3, 30 + 10 * g_tfSpeed) : g_tfTool == 2 ? (g_tfBan < 10 ? std::string(kTfBans[g_tfBan].icon) : g_tfBan == 10 ? TfSignFile(4, kTfWeights[g_tfWeight]) : "sign_end.png") : "sign_arrow.png";
        V3 up = on; up.y += 6; TfIcon(dl, up, f.c_str(), 20);
    }
    // a curve dragged from an entrance dot to an exit ring (as in the picture) does what two clicks do
    if (g_tfDrag >= 0) {
        const eng::TrNode* n = TfJunction();
        ImVec2 s;
        if (!n || g_tfDrag >= (int)n->roads.size()) { g_tfDrag = -1; return; }
        if (TfProj(TfLaneEnd(*n, n->roads[g_tfDrag], true), s)) dl->AddLine(s, io.MousePos, kTfColors[g_tfDrag % 8], 4);
        if (ImGui::IsMouseReleased(0)) {
            for (size_t k = 0; k < n->roads.size(); ++k) {
                ImVec2 e; if ((int)k != g_tfDrag && n->roads[k].oneway != 2 && TfHasLane(n->roads[k]) && TfProj(TfLaneEnd(*n, n->roads[k], false), e) && hypotf(e.x - io.MousePos.x, e.y - io.MousePos.y) < 24) {
                    TfToggle(n->p, n->roads[g_tfDrag].deg, n->roads[k].deg); break; }
            }
            g_tfDrag = -1;
        }
        return;
    }
    if (!ImGui::IsMouseClicked(0)) return;
    g_tfRead = 0;
    if (g_tfTool == 0) {            // junction: an entrance dot, an exit ring, or another junction
        if (const eng::TrNode* n = TfJunction()) {
            for (size_t i = 0; i < n->roads.size(); ++i) {
                ImVec2 s; if (n->roads[i].oneway != 1 && TfHasLane(n->roads[i]) && TfProj(TfLaneEnd(*n, n->roads[i], true), s) && hypotf(s.x - io.MousePos.x, s.y - io.MousePos.y) < 16) { g_tfFrom = g_tfDrag = (int)i; return; }
            }
            if (g_tfFrom >= 0 && g_tfFrom < (int)n->roads.size()) for (size_t k = 0; k < n->roads.size(); ++k) {
                ImVec2 e; if ((int)k != g_tfFrom && n->roads[k].oneway != 2 && TfHasLane(n->roads[k]) && TfProj(TfLaneEnd(*n, n->roads[k], false), e) && hypotf(e.x - io.MousePos.x, e.y - io.MousePos.y) < 16) {
                    TfToggle(n->p, n->roads[g_tfFrom].deg, n->roads[k].deg); return; }
            }
        }
        float best = 30; for (auto& n : g_tfNodes) { const float d = hypotf(n.p.x - hit.x, n.p.z - hit.z); if (n.roads.size() >= 3 && d < best) { best = d; g_tfSel = n.p; g_tfHasSel = true; g_tfFrom = -1; } }
        return;
    }
    if (g_tfTool == 4) {            // take a sign away
        float best = 20; V3 at{}; bool found = false;
        for (auto& n : g_tfNodes) { const float d = hypotf(n.p.x - hit.x, n.p.z - hit.z); if (n.roads.size() == 2 && d < best) { best = d; at = n.p; found = true; } }
        if (found) eng::TrafficQueue({ 1, at, at });
        return;
    }
    if (!road) return;
    if (g_tfTool == 7) { TfBoulevard(hit); return; }
    if (g_tfTool == 8) {      // a block signal: off where one stands for this way, else on (roads with tracks only)
        if (g_tfRoadType != 4) return;
        const V3 d{ ahead.x - on.x, 0, ahead.z - on.z };
        bool there = false; for (auto& s : g_tfSigs) there = there || (hypotf(s.p.x - on.x, s.p.z - on.z) < 6 && s.d.x * d.x + s.d.z * d.z > 0);
        eng::SignalSet(on, d, !there); g_tfRead = 0; return;
    }
    if (g_tfTool >= 5) { eng::TrafficQueue({ g_tfTool == 5 ? 4 : 5, on, on, kInfRoads[g_tfRoad].type, kInfRoads[g_tfRoad].sub }); return; }
    eng::TrCmd c{ 0, on, ahead }; c.both = g_tfBoth;
    if (g_tfTool == 1) { c.a = 3; c.b = 30 + 10 * g_tfSpeed; }
    else if (g_tfTool == 2) { if (g_tfBan < 10) c.a = kTfBans[g_tfBan].id; else if (g_tfBan == 10) { c.a = 4; c.b = kTfWeights[g_tfWeight]; } else c.a = 1; }
    else { c.kind = 3; c.a = g_tfOneWay; c.both = false; }
    eng::TrafficQueue(c);
}

// ---- the tab --------------------------------------------------------------------------------------------------------
static bool TfIconButton(const char* id, const char* file, bool on, float size) {
    ImGui::PushID(id);
    ImGui::PushStyleColor(ImGuiCol_Button, on ? ImVec4(0.57f, 0.18f, 0.15f, 1) : ImVec4(0, 0, 0, 0.08f));
    void* t = EdIcon(file);
    const bool hit = t ? ImGui::ImageButton("##i", (ImTextureID)(intptr_t)t, ImVec2(size, size)) : ImGui::Button(id, ImVec2(size, size));
    ImGui::PopStyleColor(); ImGui::PopID();
    return hit;
}
static void TfBody() {
    if (!eng::TrafficOk()) { ImGui::TextUnformatted(T("Эта версия игры не поддерживается вкладкой «Трафик».")); return; }
    if (ImGui::Button(g_tfPick ? T("Выбор на карте включён (ПКМ - назад)") : T("Включить выбор на карте"))) g_tfPick = !g_tfPick;
    if (ImGui::Checkbox(T("Стрелки полос на дороге"), &g_tfArrows)) SettingsSave();
    const char* tools[] = { T("Перекрёсток и повороты"), T("Ограничение скорости"), T("Запреты транспорту"), T("Одностороннее движение"), T("Убрать знак"), T("Апгрейд дороги"), T("Фонари и опоры на другую сторону"), T("Улицу в бульвар"), T("Семафор для поездов и трамваев") };
    for (int i = 0; i < 9; ++i) if (ImGui::RadioButton(tools[i], g_tfTool == i)) { g_tfTool = i; g_tfPick = true; g_tfHasSel = false; g_tfFrom = g_tfDrag = -1; }
    ImGui::Separator();
    if (g_tfTool == 0) {
        const eng::TrNode* n = TfJunction();
        if (!n) { ImGui::TextUnformatted(T("Нажмите на перекрёсток (оранжевый круг).")); return; }
        if (n->cross >= 0) {
            const char* files[] = { "sign_icon_cross_none.png", "sign_icon_cross_signs.png", "sign_icon_cross_signal.png" };
            const char* names[] = { T("без знаков"), T("главная дорога"), T("светофор") };
            for (int m = 0; m < 3; ++m) {
                if (m) ImGui::SameLine();
                if (TfIconButton(names[m], files[m], n->cross == m, 40)) { eng::TrafficQueue({ 2, n->p, n->p, m }); g_tfRead = 0; }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", names[m]);
            }
            if (n->cross == 2 && !n->lit)
                ImGui::TextColored(ImVec4(0.85f, 0.2f, 0.1f, 1), "%s", T("Светофор без электричества: он выключен, все едут как без знаков. Нужна подстанция рядом с перекрёстком."));
        }
        ImGui::SetNextItemWidth(FitW(200));
        if (ImGui::BeginCombo(T("кому запрещать"), T(kTfWho[g_tfWho].name))) {
            for (int w = 0; w < kTfWhoN; ++w) if (ImGui::Selectable(T(kTfWho[w].name), g_tfWho == w)) { g_tfWho = w; g_tfRead = 0; g_tfFrom = g_tfDrag = -1; }
            ImGui::EndCombo();
        }
        {   int lanes = 0; for (auto& r : n->roads) lanes += TfHasLane(r);
            if (lanes < 2) { ImGui::TextUnformatted(T("Здесь нет трамвайных путей.")); return; } }
        ImGui::TextUnformatted(T("Куда можно ехать с каждого въезда (номер - как на карте):"));
        for (size_t i = 0; i < n->roads.size(); ++i) {
            if (n->roads[i].oneway == 1 || !TfHasLane(n->roads[i])) continue;
            ImGui::PushID((int)i);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kTfColors[i % 8]), T("Въезд %d:"), (int)i + 1);
            for (size_t k = 0; k < n->roads.size(); ++k) {
                if (k == i || n->roads[k].oneway == 2 || !TfHasLane(n->roads[k])) continue;
                bool can = !TfBanned(n->p, n->roads[i].deg, n->roads[k].deg);
                char label[96]; snprintf(label, sizeof(label), "%s (%d)##%d", TfWay(n->roads[i].deg, n->roads[k].deg), (int)k + 1, (int)k);
                FlowSameLine(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(label, nullptr, true).x);   // five exits do not fit one line
                if (ImGui::Checkbox(label, &can)) TfToggle(n->p, n->roads[i].deg, n->roads[k].deg);
            }
            ImGui::PopID();
        }
        if (ImGui::Button(T("Разрешить всё на этом перекрёстке"))) {
            for (auto& a : n->roads) for (auto& b : n->roads) for (auto& w : kTfWho) if (TfRule(n->p, a.deg, b.deg, w.bits)) eng::TurnSet({ n->p.x, n->p.z, a.deg, b.deg, w.bits }, false);
            g_tfRead = 0;
        }
        ImGui::TextDisabled("%s", T("Запреты поворотов хранит мод, знаки и светофоры - сама игра."));
    } else if (g_tfTool == 1) {
        for (int i = 0; i < 7; ++i) { char f[32]; snprintf(f, sizeof(f), "sign_max%d.png", i + 3); if (i) ImGui::SameLine(); if (TfIconButton(f, f, g_tfSpeed == i, 38)) { g_tfSpeed = i; g_tfPick = true; } }
        ImGui::Checkbox(T("В обе стороны"), &g_tfBoth);
        ImGui::TextUnformatted(T("Нажмите на дорогу: знак встанет для полосы, по которой кликнули."));
    } else if (g_tfTool == 2) {
        for (int i = 0; i < 12; ++i) {
            const char* f = i < 10 ? kTfBans[i].icon : i == 10 ? "sign_weight3.png" : "sign_end.png";
            if (i % 6) ImGui::SameLine();
            char id[8]; snprintf(id, sizeof(id), "b%d", i);
            if (TfIconButton(id, f, g_tfBan == i, 38)) { g_tfBan = i; g_tfPick = true; }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", i < 10 ? T(kTfBans[i].name) : i == 10 ? T("ограничение массы") : T("конец ограничений"));
        }
        ImGui::TextUnformatted(g_tfBan < 10 ? T(kTfBans[g_tfBan].name) : g_tfBan == 10 ? T("ограничение массы") : T("конец ограничений"));
        if (g_tfBan == 10) { char t[16]; snprintf(t, sizeof(t), "%d t", kTfWeights[g_tfWeight]); ImGui::SliderInt("##tfw", &g_tfWeight, 0, 9, t); }
        ImGui::Checkbox(T("В обе стороны"), &g_tfBoth);
        ImGui::TextUnformatted(T("Нажмите на дорогу: знак встанет для полосы, по которой кликнули."));
    } else if (g_tfTool == 3) {
        if (ImGui::RadioButton(T("Односторонняя (в сторону полосы клика)"), g_tfOneWay == 1)) g_tfOneWay = 1;
        if (ImGui::RadioButton(T("Двусторонняя"), g_tfOneWay == 0)) g_tfOneWay = 0;
        ImGui::TextUnformatted(T("Меняется вся улица между перекрёстками."));
    } else if (g_tfTool == 5) {
        ImGui::SetNextItemWidth(FitW(240));
        if (ImGui::BeginCombo(T("новый вид"), T(kInfRoads[g_tfRoad].name))) {
            for (int i = 0; i < (int)(sizeof(kInfRoads) / sizeof(kInfRoads[0])); ++i) if (kInfRoads[i].type < 8) {
                if (void* ic = Icon(kInfRoads[i].tool)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(22, 22)); ImGui::SameLine(); }
                if (ImGui::Selectable(T(kInfRoads[i].name), g_tfRoad == i)) { g_tfRoad = i; g_tfPick = true; }
            }
            ImGui::EndCombo();
        }
        ImGui::TextUnformatted(T("Нажмите на дорогу: меняется вся улица между перекрёстками, построенная или запланированная."));
        ImGui::TextDisabled("%s", T("Построенная дорога уходит на модернизацию, как в игре. Мосты, тоннели и однополосные не меняются."));
    } else if (g_tfTool == 8) {
        ImGui::TextWrapped("%s", T("Нажмите на дорогу с рельсами с той стороны, по которой едут к семафору. Поезд или трамвай ждёт перед ним, пока участок до следующего семафора в ту же сторону занят. Повторное нажатие убирает семафор."));
        ImGui::Text(T("Семафоров: %d"), (int)g_tfSigs.size());
    } else if (g_tfTool == 7) {
        ImGui::SetNextItemWidth(FitW(220));
        if (ImGui::BeginCombo(T("вид второй полосы"), g_infKind2 < 0 ? T("как основная") : T(kInfRoads[g_infKind2].name))) {
            if (ImGui::Selectable(T("как основная"), g_infKind2 < 0)) { g_infKind2 = -1; SettingsSave(); }
            for (int i = 0; i < (int)(sizeof(kInfRoads) / sizeof(kInfRoads[0])); ++i) if (kInfRoads[i].type < 8)
                if (ImGui::Selectable(T(kInfRoads[i].name), g_infKind2 == i)) { g_infKind2 = i; SettingsSave(); }
            ImGui::EndCombo();
        }
        ImGui::SetNextItemWidth(FitW(160));
        if (ImGui::InputFloat(T("расстояние между осями, м"), &g_infParallelDist, 1, 5, "%.0f")) { g_infParallelDist = std::clamp(g_infParallelDist, 12.0f, 200.0f); SettingsSave(); }
        if (ImGui::Checkbox(T("ж/д между полосами"), &g_infMidRail)) SettingsSave();
        ImGui::TextUnformatted(T("Нажмите на улицу с той стороны, где пристроить вторую половину."));
    } else if (g_tfTool == 6) {
        ImGui::TextUnformatted(T("Нажмите на улицу с фонарями или контактной сетью: опоры перейдут на другую сторону."));
    } else ImGui::TextUnformatted(T("Нажмите на знак на дороге."));
    if (g_tfTool == 1 || g_tfTool == 2) ImGui::TextDisabled("%s", T("Цветная полоса на дороге - докуда действует знак (до перекрёстка или следующего знака)."));
}

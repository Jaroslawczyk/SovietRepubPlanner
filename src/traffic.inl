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
                                { 0x1000, "грузовики", "sign_no_cargo.png" }, { 0x100, "сельхозтехника", "sign_no_agri.png" } };
static bool g_tfHasSel = false; static V3 g_tfSel{};
static std::vector<eng::TrNode> g_tfNodes;
static std::vector<eng::TurnBan> g_tfBans;
static std::vector<eng::NetPiece> g_tfOne;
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
static bool TfRule(const V3& j, int from, int to, int who) {
    for (auto& b : g_tfBans) if (b.who == who && fabsf(b.x - j.x) < 2 && fabsf(b.z - j.z) < 2 && fabsf(TfWrap((float)(b.from - from))) <= 20 && fabsf(TfWrap((float)(b.to - to))) <= 20) return true;
    return false;
}
// closed to the kind of vehicle being looked at (a ban for everyone closes it to each)
static bool TfBanned(const V3& j, int from, int to) { return TfRule(j, from, to, 0) || (kTfWho[g_tfWho].bits && TfRule(j, from, to, kTfWho[g_tfWho].bits)); }
static void TfToggle(const V3& j, int from, int to) {
    const int who = kTfWho[g_tfWho].bits;
    if (who && TfRule(j, from, to, 0)) return;          // closed to everyone: lift that first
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
        for (int w = 1; w < 5; ++w) {
            bool has = false; for (size_t i = 0; i < n.roads.size(); ++i) has = has || (i != from && TfRule(j, fd, n.roads[i].deg, kTfWho[w].bits));
            if (!has) continue;
            ImVec2 p; V3 at = TfAt(j, fd, 27.0f + 4.0f * k++, -6.0f); at.y += 1;
            if (TfProj(at, p)) if (void* t = EdIcon(kTfWho[w].icon)) dl->AddImage((ImTextureID)(intptr_t)t, ImVec2(p.x - 12, p.y - 12), ImVec2(p.x + 12, p.y + 12));
        } }
    // local frame: f forwards (towards the junction), r to the right of travel
    const float side = -2.4f, base = 18.0f;
    auto at = [&](float f, float r) { return TfAt(j, fd, base - f, side - r); };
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
static void TfCurve(ImDrawList* dl, const V3& a, const V3& j, const V3& b, ImU32 col, float w) {
    ImVec2 prev; bool had = false;
    for (int k = 0; k <= 20; ++k) {
        const float t = k / 20.0f, u = 1 - t;
        V3 p{ u * u * a.x + 2 * u * t * j.x + t * t * b.x, u * u * a.y + 2 * u * t * j.y + t * t * b.y + 0.2f, u * u * a.z + 2 * u * t * j.z + t * t * b.z };
        ImVec2 s; const bool ok = TfProj(p, s);
        if (ok && had) dl->AddLine(prev, s, col, w);
        prev = s; had = ok;
    }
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
    eng::TurnList(g_tfBans);
    const bool shown = g_infOpen && g_trafficTab;
    g_tfNodes.clear(); g_tfOne.clear();
    if (!shown && g_tfBans.empty()) return;
    eng::TrafficList(g_tfLook, 900, g_tfNodes);
    g_tfZones.clear();
    if (shown) { std::vector<eng::NetNode> nn; std::vector<eng::NetPiece> all; eng::ListNetPieces(0xf7a0, all, nn);
        TfZoneBuild(all);
        for (auto& p : all) if ((p.oneway == 1 || p.oneway == 2) && hypotf(p.pts[0].x - g_tfLook.x, p.pts[0].z - g_tfLook.z) < 900) g_tfOne.push_back(std::move(p)); }
}
static void TfDraw() {
    if (!eng::TrafficOk()) return;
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
        for (size_t i = 0; i < n->roads.size(); ++i) {
            const auto& in = n->roads[i]; if (in.oneway == 1) continue;
            const ImU32 col = kTfColors[i % 8];
            const V3 a = TfAt(n->p, in.deg, 32, -3);
            ImVec2 s; if (TfProj(a, s)) { dl->AddCircleFilled(s, (int)i == g_tfFrom ? 13.0f : 10.0f, col); char t[8]; snprintf(t, sizeof(t), "%d", (int)i + 1);
                dl->AddText(ImVec2(s.x - 4, s.y - 8), IM_COL32(20, 20, 20, 255), t); }
            if (g_tfFrom >= 0 && (int)i != g_tfFrom) continue;
            for (size_t k = 0; k < n->roads.size(); ++k) {
                const auto& out = n->roads[k]; if (k == i || out.oneway == 2) continue;
                const V3 b = TfAt(n->p, out.deg, 32, 3);
                const bool no = TfBanned(n->p, in.deg, out.deg);
                if (!no) TfCurve(dl, a, n->p, b, col, g_tfFrom >= 0 ? 4.0f : 2.5f);
                ImVec2 e; if (g_tfFrom >= 0 && TfProj(b, e)) {
                    dl->AddCircle(e, 10, col, 0, 3);
                    if (no) { dl->AddLine(ImVec2(e.x - 7, e.y - 7), ImVec2(e.x + 7, e.y + 7), IM_COL32(230, 40, 30, 255), 4); dl->AddLine(ImVec2(e.x - 7, e.y + 7), ImVec2(e.x + 7, e.y - 7), IM_COL32(230, 40, 30, 255), 4); }
                }
            }
        }
    }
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
        best = d; found = true; const float l = sqrtf(l2);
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
    if (road && g_tfTool >= 5) {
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
        if (TfProj(TfAt(n->p, n->roads[g_tfDrag].deg, 32, -3), s)) dl->AddLine(s, io.MousePos, kTfColors[g_tfDrag % 8], 4);
        if (ImGui::IsMouseReleased(0)) {
            for (size_t k = 0; k < n->roads.size(); ++k) {
                ImVec2 e; if ((int)k != g_tfDrag && n->roads[k].oneway != 2 && TfProj(TfAt(n->p, n->roads[k].deg, 32, 3), e) && hypotf(e.x - io.MousePos.x, e.y - io.MousePos.y) < 24) {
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
                ImVec2 s; if (n->roads[i].oneway != 1 && TfProj(TfAt(n->p, n->roads[i].deg, 32, -3), s) && hypotf(s.x - io.MousePos.x, s.y - io.MousePos.y) < 16) { g_tfFrom = g_tfDrag = (int)i; return; }
            }
            if (g_tfFrom >= 0 && g_tfFrom < (int)n->roads.size()) for (size_t k = 0; k < n->roads.size(); ++k) {
                ImVec2 e; if ((int)k != g_tfFrom && n->roads[k].oneway != 2 && TfProj(TfAt(n->p, n->roads[k].deg, 32, 3), e) && hypotf(e.x - io.MousePos.x, e.y - io.MousePos.y) < 16) {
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
    const char* tools[] = { T("Перекрёсток и повороты"), T("Ограничение скорости"), T("Запреты транспорту"), T("Одностороннее движение"), T("Убрать знак"), T("Апгрейд дороги"), T("Фонари и опоры на другую сторону") };
    for (int i = 0; i < 7; ++i) if (ImGui::RadioButton(tools[i], g_tfTool == i)) { g_tfTool = i; g_tfPick = true; g_tfHasSel = false; g_tfFrom = g_tfDrag = -1; }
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
        }
        ImGui::SetNextItemWidth(FitW(200));
        if (ImGui::BeginCombo(T("кому запрещать"), T(kTfWho[g_tfWho].name))) {
            for (int w = 0; w < 5; ++w) if (ImGui::Selectable(T(kTfWho[w].name), g_tfWho == w)) { g_tfWho = w; g_tfRead = 0; }
            ImGui::EndCombo();
        }
        ImGui::TextUnformatted(T("Куда можно ехать с каждого въезда (номер - как на карте):"));
        for (size_t i = 0; i < n->roads.size(); ++i) {
            if (n->roads[i].oneway == 1) continue;
            ImGui::PushID((int)i);
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kTfColors[i % 8]), T("Въезд %d:"), (int)i + 1);
            for (size_t k = 0; k < n->roads.size(); ++k) {
                if (k == i || n->roads[k].oneway == 2) continue;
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
    } else if (g_tfTool == 6) {
        ImGui::TextUnformatted(T("Нажмите на улицу с фонарями или контактной сетью: опоры перейдут на другую сторону."));
    } else ImGui::TextUnformatted(T("Нажмите на знак на дороге."));
    if (g_tfTool == 1 || g_tfTool == 2) ImGui::TextDisabled("%s", T("Цветная полоса на дороге - докуда действует знак (до перекрёстка или следующего знака)."));
}

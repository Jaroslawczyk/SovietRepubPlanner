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
// figure stamps (user 2026-12-05: "add figures to the line and brushes - pick different figures and plant them, set
// their size and density"): one click puts the figure's centre
int   g_plStamp = 0;                         // 0 circle, 1 ring, 2 square, 3 triangle, 4 star, 5 heart, 6 rhombus, 7 hexagon
float g_plStampSize = 30;                    // across, m
float g_plStampRot = 0;                      // turn, degrees
// the edge and the inside apart (area planting): the edge in its own plants and spacing
bool  g_plEdgeSep = false;
float g_plStepEdge = 4;
std::vector<std::pair<std::string, int>> g_plMixEdge;

#include "plantfigures.inl"
int g_plFigGroup = 0;   // the figure group shown in the tab
int g_plDetail = 80;    // figure detail: cells across its longer side
std::wstring g_plPicName;   // the picture picked from the folder (g_plStamp 1000)
std::string g_plClassPlant[7];   // a picture's colour classes: the plant of each ("" = automatic)
std::vector<int> g_plCls;        // the colour class of each planned plant (0: none)
// the mask of the current figure, kept until the figure or the detail changes
static const PlMask& PlCurMask() {
    static PlMask m; static int kStamp = -1, kDetail = -1; static std::wstring kPic;
    if (kStamp != g_plStamp || kDetail != g_plDetail || (g_plStamp == 1000 && kPic != g_plPicName)) {
        kStamp = g_plStamp; kDetail = g_plDetail; kPic = g_plPicName;
        if (g_plStamp == 1000) m = g_plPicName.empty() ? PlMask() : PlLoadPicture(PlPicDir() + g_plPicName, g_plDetail);
        else if (g_plStamp >= 100 && g_plStamp - 100 < kPlFigN) m = PlRenderGlyph(kPlFigs[g_plStamp - 100], g_plDetail);
        else m = PlMask();
    }
    return m;
}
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

// the figure's outlines round centre c (a ring: two)
static std::vector<std::vector<V3>> PlStampOutlines(const V3& c) {
    const float R = std::max(2.0f, g_plStampSize / 2), rot = g_plStampRot * 3.14159f / 180; std::vector<std::vector<V3>> out;
    auto poly = [&](const std::vector<std::pair<float, float>>& uv) { std::vector<V3> o;
        for (auto& q : uv) { float x = q.first * R, z = q.second * R; o.push_back({ c.x + x * cosf(rot) - z * sinf(rot), 0, c.z + x * sinf(rot) + z * cosf(rot) }); } return o; };
    auto ngon = [&](int n, float r, float a0) { std::vector<std::pair<float, float>> uv; for (int k = 0; k < n; ++k) { float a = a0 + 6.2832f * k / n; uv.push_back({ cosf(a) * r, sinf(a) * r }); } return uv; };
    switch (g_plStamp) {
    case 0: out.push_back(poly(ngon(48, 1, 0))); break;
    case 1: out.push_back(poly(ngon(48, 1, 0))); out.push_back(poly(ngon(36, 0.6f, 0))); break;
    case 2: out.push_back(poly({ { -0.71f, -0.71f }, { 0.71f, -0.71f }, { 0.71f, 0.71f }, { -0.71f, 0.71f } })); break;
    case 3: out.push_back(poly(ngon(3, 1, -1.5708f))); break;
    case 4: { std::vector<std::pair<float, float>> uv; for (int k = 0; k < 10; ++k) { float a = -1.5708f + 6.2832f * k / 10, r = k & 1 ? 0.42f : 1.0f; uv.push_back({ cosf(a) * r, sinf(a) * r }); } out.push_back(poly(uv)); break; }
    case 5: { std::vector<std::pair<float, float>> uv; for (int k = 0; k < 48; ++k) { float t = 6.2832f * k / 48;
                float x = 16 * powf(sinf(t), 3), z = 13 * cosf(t) - 5 * cosf(2 * t) - 2 * cosf(3 * t) - cosf(4 * t); uv.push_back({ x / 17, z / 17 }); } out.push_back(poly(uv)); break; }   // (point down on the map)
    case 6: out.push_back(poly({ { 0, -1 }, { 0.65f, 0 }, { 0, 1 }, { -0.65f, 0 } })); break;
    default: out.push_back(poly(ngon(6, 1, 0))); break;
    }
    return out;
}
static bool PlInside(const std::vector<V3>& poly, float x, float z) {
    bool in = false; for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
        if (((poly[i].z > z) != (poly[j].z > z)) && (x < (poly[j].x - poly[i].x) * (z - poly[i].z) / (poly[j].z - poly[i].z) + poly[i].x)) in = !in;
    return in;
}

// the plant for the next point: by the shares picked, else a mix of the park's broadleaf and conifer trees
static std::string PlPick(unsigned& rnd, const std::vector<std::pair<std::string, int>>& g_plMix) {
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
    g_plPts.clear(); g_plKinds.clear(); g_plCls.clear(); std::vector<int> cls;
    const bool stamp = g_plTool == 5 && !g_plZone.empty();
    if (g_plZone.size() < 2 && !stamp) { g_plNote.clear(); return; }
    const float st = std::max(1.5f, g_plStep);
    std::vector<V3> pts; std::set<size_t> edgeSet;   // indices of the edge plants (their own mix when the edge is apart)
    auto along = [&](const std::vector<V3>& line, bool closed, float off) {   // every st m along the line, off m to its left
        const size_t n = line.size(); if (n < 2) return; float carry = 0;
        for (size_t i = 0; i + (closed ? 0 : 1) < n; ++i) {
            const V3 &a = line[i], &b = line[(i + 1) % n]; float L = hypotf(b.x - a.x, b.z - a.z); if (L < 0.01f) continue;
            float ux = (b.x - a.x) / L, uz = (b.z - a.z) / L;
            for (float s = carry; s <= L; s += st) pts.push_back({ a.x + ux * s - uz * off, 0, a.z + uz * s + ux * off });
            carry = st - fmodf(L - carry, st); if (carry >= st) carry = 0;
        } };
    const bool maskFig = stamp && (g_plStamp == 1000 || (g_plStamp >= 100 && g_plStamp - 100 < kPlFigN));
    if (maskFig) {   // a figure / picture mask: planted on its cells (its edge cells for "along the edge"), each with its colour class
        const PlMask& f = PlCurMask(); const int W = f.W, H = f.H; const V3 c = g_plZone[0];
        if (W <= 0 || H <= 0) { g_plNote = T("Картинка не загружена"); return; }
        const float cell = std::max(0.5f, g_plStampSize) / std::max(W, H), rot = g_plStampRot * 3.14159f / 180;
        auto filled = [&](int x, int y) { return f.at(x, y) != 0; };
        auto edgeCell = [&](int x, int y) { return filled(x, y) && (!filled(x - 1, y) || !filled(x + 1, y) || !filled(x, y - 1) || !filled(x, y + 1)); };
        auto sample = [&](float step, int want) {   // want: 0 all filled, 1 edge cells, 2 inner cells
            unsigned rnd = 4242; int row = 0;
            for (float lz = -H * cell / 2 + step / 2; lz < H * cell / 2; lz += step * 0.866f, ++row)
                for (float lx = -W * cell / 2 + step / 2 + (row & 1) * step / 2; lx < W * cell / 2; lx += step) {
                    rnd = rnd * 1664525u + 1013904223u; float jx = (((rnd >> 9) % 1000) / 1000.0f - 0.5f) * step * g_plJitter / 100;
                    rnd = rnd * 1664525u + 1013904223u; float jz = (((rnd >> 9) % 1000) / 1000.0f - 0.5f) * step * g_plJitter / 100;
                    const float ux = lx + jx, uz = lz + jz; const int mx = (int)floorf(ux / cell + W / 2.0f), my = (int)floorf(H / 2.0f - uz / cell);
                    if (!filled(mx, my) || (want == 1 && !edgeCell(mx, my)) || (want == 2 && edgeCell(mx, my))) continue;
                    pts.push_back({ c.x + ux * cosf(rot) - uz * sinf(rot), 0, c.z + ux * sinf(rot) + uz * cosf(rot) }); cls.push_back(f.at(mx, my));
                } };
        if (g_plMode == 1) sample(std::min(st, cell), 1);
        else if (g_plEdgeSep) { const size_t n0 = pts.size(); sample(std::max(0.8f, std::min(g_plStepEdge, cell)), 1); for (size_t k = n0; k < pts.size(); ++k) edgeSet.insert(k); sample(st, 2); }
        else sample(st, 0);
    } else {
    std::vector<std::vector<V3>> shapes;
    if (stamp) shapes = PlStampOutlines(g_plZone[0]); else if (g_plTool != 0) shapes.push_back(PlShape(true));
    auto inAll = [&](float x, float z) { bool in = false; for (auto& sh : shapes) if (PlInside(sh, x, z)) in = !in; return in; };   // (a ring: between its circles)
    auto distEdge = [&](float x, float z) { float d = 1e9f; for (auto& sh : shapes) for (size_t i = 0; i < sh.size(); ++i) { const V3 &a = sh[i], &b = sh[(i + 1) % sh.size()];
        float dx = b.x - a.x, dz = b.z - a.z, l2 = dx * dx + dz * dz, t = l2 > 1e-6f ? std::clamp(((x - a.x) * dx + (z - a.z) * dz) / l2, 0.0f, 1.0f) : 0; d = std::min(d, hypotf(a.x + dx * t - x, a.z + dz * t - z)); } return d; };
    if (g_plTool == 0) { for (int r = 0; r < g_plRows; ++r) along(g_plZone, false, (r - (g_plRows - 1) / 2.0f) * st); }
    else if (g_plMode == 1) { for (auto& sh : shapes) for (int r = 0; r < g_plRows; ++r) along(sh, true, -r * st); }   // rows inward (the zone drawn counter-clockwise: left is in)
    else {
        if (g_plEdgeSep) {   // the edge: its own spacing, then the inside kept clear of it
            const float keepSt = st; (void)keepSt;
            for (auto& sh : shapes) { const size_t n0 = pts.size(); auto along2 = [&](const std::vector<V3>& line) { const float se = std::max(1.5f, g_plStepEdge); float carry = 0;
                for (size_t i = 0; i < line.size(); ++i) { const V3 &a = line[i], &b = line[(i + 1) % line.size()]; float L = hypotf(b.x - a.x, b.z - a.z); if (L < 0.01f) continue;
                    float ux = (b.x - a.x) / L, uz = (b.z - a.z) / L; for (float q = carry; q <= L; q += se) pts.push_back({ a.x + ux * q, 0, a.z + uz * q });
                    carry = se - fmodf(L - carry, se); if (carry >= se) carry = 0; } }; along2(sh); for (size_t k = n0; k < pts.size(); ++k) edgeSet.insert(k); }
        }
        if (shapes.empty() || shapes[0].size() < 3) return;
        const auto& sh = shapes[0];
        float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f; for (auto& p : sh) { x0 = std::min(x0, p.x); x1 = std::max(x1, p.x); z0 = std::min(z0, p.z); z1 = std::max(z1, p.z); }
        unsigned rnd = 12345; int row = 0;
        for (float z = z0 + st / 2; z < z1; z += st * 0.866f, ++row)        // rows offset by half a step: an even, natural spread
            for (float x = x0 + st / 2 + (row & 1) * st / 2; x < x1; x += st) {
                rnd = rnd * 1664525u + 1013904223u; float jx = (((rnd >> 9) % 1000) / 1000.0f - 0.5f) * st * g_plJitter / 100;
                rnd = rnd * 1664525u + 1013904223u; float jz = (((rnd >> 9) % 1000) / 1000.0f - 0.5f) * st * g_plJitter / 100;
                if (inAll(x + jx, z + jz) && (!g_plEdgeSep || distEdge(x + jx, z + jz) > std::max(1.5f, std::min(g_plStepEdge, st)))) pts.push_back({ x + jx, 0, z + jz });
            }
    }
    }
    unsigned rnd = 777; int skipped = 0; unsigned rd = 99;
    for (auto& p : pts) {
        rd = rd * 1664525u + 1013904223u; if ((int)((rd >> 8) % 100) >= g_plDensity) continue;   // density: this spot left empty
        p.y = eng::TerrainHeight(p.x, p.z);
        if (eng::Occupied(p.x, p.z) == 1 || p.y < 0.5f) { ++skipped; continue; }   // not on buildings, roads or water
        const size_t pi = &p - &pts[0]; const int ck = pi < cls.size() ? cls[pi] : 0;
        std::string kind;
        if (g_plStamp == 1000 && ck > 0) {   // a picture: the plant of the colour class (automatic: one kind per class)
            static const char* kAutoCls[7] = { "", "pine2", "topol", "strom", "strom2", "pine3", "kriak" };
            kind = !g_plClassPlant[ck].empty() ? g_plClassPlant[ck] : (ck == 1 ? PlPick(rnd, g_plMix) : kAutoCls[ck]);
        } else kind = PlPick(rnd, edgeSet.count(pi) ? (g_plMixEdge.empty() ? g_plMix : g_plMixEdge) : g_plMix);
        g_plPts.push_back(p); g_plKinds.push_back(kind); g_plCls.push_back(g_plStamp == 1000 ? ck : 0);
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
    g_plMode = mode == 0 ? 2 : std::min(mode, 2); g_plTool = mode == 0 ? 0 : 3; g_plShape = mode >= 5 ? 0 : shape; g_plStep = step; g_plRows = rows; g_plMix = mix;
    g_plZone = { { c.x - half, 0, c.z - half }, { c.x + half, 0, c.z - half }, { c.x + half, 0, c.z + half }, { c.x - half, 0, c.z + half } };
    if (g_plTool == 0) g_plZone = { { c.x - half, 0, c.z - half }, { c.x, 0, c.z + half * 0.3f }, { c.x + half, 0, c.z - half * 0.2f } };   // (a line of 3 points)
    if (mode >= 5) { g_plTool = 5; g_plStamp = shape; g_plFigGroup = shape >= 100 && shape - 100 < kPlFigN ? kPlFigs[shape - 100].group : 0; if (rows > 1) g_plDetail = rows; if (shape == 1000) { auto ps = PlPictures(); if (!ps.empty()) g_plPicName = ps[0]; g_plFigGroup = kPlGroupPics; } g_plStampSize = half * 2; g_plMode = mode == 6 ? 2 : 1; g_plEdgeSep = mode == 6; g_plZone = { c }; }   // (5: a figure along its edge, 6: filled with its edge apart; shape = the figure)
    g_parkOpen = true; g_plForceTab = true; g_plTab = true; PlGenerate();
    Log("planttest: mode %d shape %d step %.1f rows %d: %s", mode, shape, step, rows, g_plNote.c_str());
    if (build) PlantsBuild();
}
// the preview colour of a plant kind: by its place in the lists (green on green was not to be seen - user 2026-12-05)
static ImU32 PlKindCol(const std::string& k) {
    static const ImU32 pal[] = { IM_COL32(235, 60, 60, 240), IM_COL32(255, 160, 30, 240), IM_COL32(255, 235, 60, 240), IM_COL32(60, 150, 255, 240),
                                 IM_COL32(220, 80, 230, 240), IM_COL32(250, 250, 250, 240), IM_COL32(40, 230, 230, 240), IM_COL32(180, 110, 50, 240) };
    int i = 0; for (auto& m : g_plMix) { if (m.first == k) return pal[i % 8]; ++i; }
    for (auto& m : g_plMixEdge) { if (m.first == k) return pal[i % 8]; ++i; }
    for (int a = 0; a < 7; ++a) if (k == kParkTrees[a]) return pal[(i + a) % 8];
    return pal[(i + (int)(std::hash<std::string>()(k) % 8)) % 8];
}
static void PlantsDraw() {
    PlantTestTick();
    if (!g_plTab || !g_parkOpen) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (g_plTool == 5 && !g_plZone.empty()) { for (auto sh : PlStampOutlines(g_plZone[0])) { for (auto& p : sh) p.y = eng::TerrainHeight(p.x, p.z) + 1; sh.push_back(sh.front()); DrawPolyline(dl, sh, IM_COL32(60, 140, 60, 200), 2.0f); } }
    else if (g_plZone.size() >= 2) {
        std::vector<V3> line; for (auto p : (g_plTool == 0 ? g_plZone : PlShape(true))) { p.y = eng::TerrainHeight(p.x, p.z) + 1; line.push_back(p); }
        if (g_plTool != 0 && !line.empty()) line.push_back(line.front());
        DrawPolyline(dl, line, IM_COL32(60, 140, 60, 200), 2.0f);
    }
    for (size_t i = 0; i < g_plPts.size(); ++i) { V3 w = g_plPts[i]; w.y += 1; ImVec2 s; if (!Proj(w, s)) continue;
        const bool bush = PlantKind(g_plKinds[i]) == 2;
        dl->AddCircleFilled(s, bush ? 3.5f : 4.5f, IM_COL32(20, 20, 20, 200)); dl->AddCircleFilled(s, bush ? 2.6f : 3.5f, i < g_plCls.size() && g_plCls[i] > 0 ? kPlClassCol[g_plCls[i]] : PlKindCol(g_plKinds[i])); }
}

static void PlantsBuild() {
    if (g_plPts.empty() || eng::InstantBusy()) return;
    std::vector<eng::InstantJob> jobs;
    for (size_t i = 0; i < g_plPts.size(); ++i) { eng::InstantJob j; j.kind = 6; j.type = g_plKinds[i]; j.a = g_plPts[i]; jobs.push_back(j); }
    eng::QueueInstant(jobs);
    Log("plants tab: %d plants queued (mode %d, shape %d, step %.1f m, rows %d, %d kinds picked)", (int)jobs.size(), g_plMode, g_plShape, g_plStep, g_plRows, (int)g_plMix.size());
}

// a plant list with a share each (empty = automatic)
static bool PlMixUI(const char* label, std::vector<std::pair<std::string, int>>& mix, const char* autoText) {
    bool re = false; ImGui::PushID(label);
    std::vector<std::string> sel; for (auto& m : mix) sel.push_back(m.first);
    if (PlantPicker(label, sel, autoText)) {
        std::vector<std::pair<std::string, int>> nm;
        for (auto& s : sel) { int pc = 0; for (auto& m : mix) if (m.first == s) pc = m.second; nm.push_back({ s, pc }); }
        int used = 0, fresh = 0; for (auto& m : nm) { if (m.second > 0) used += m.second; else ++fresh; }   // new ones share what is left evenly
        for (auto& m : nm) if (m.second <= 0) m.second = fresh ? std::max(1, (100 - std::min(used, 99)) / fresh) : 0;
        mix = nm; re = true;
    }
    for (size_t i = 0; i < mix.size(); ++i) {
        ImGui::PushID((int)i);
        {   ImVec2 p = ImGui::GetCursorScreenPos(); ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + 14, p.y + 14), PlKindCol(mix[i].first), 3);
            ImGui::GetWindowDrawList()->AddRect(p, ImVec2(p.x + 14, p.y + 14), IM_COL32(40, 30, 20, 255), 3); ImGui::Dummy(ImVec2(14, 14)); FlowSameLine(); }   // (its colour on the map)
        if (void* ic = Icon(mix[i].first.c_str())) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(20, 20)); FlowSameLine(); }
        ImGui::SetNextItemWidth(FitW(150)); re |= ImGui::SliderInt(NL(mix[i].first.c_str()), &mix[i].second, 0, 100, "%d %%");
        ImGui::PopID();
    }
    if (mix.size() > 1) { int tot = 0; for (auto& m : mix) tot += m.second;
        char t[96]; snprintf(t, sizeof(t), T("сумма %d %% (доли считаются от суммы)"), tot); ImGui::TextDisabled("%s", t); }
    if (mix.empty()) {   // automatic: which kinds and their colours
        ImGui::TextDisabled("%s", T("авто:")); for (int a = 0; a < 5; ++a) { FlowSameLine(); ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + 2), ImVec2(p.x + 12, p.y + 14), PlKindCol(kParkTrees[a]), 3); ImGui::Dummy(ImVec2(12, 14)); FlowSameLine(); ImGui::TextDisabled("%s", kParkTrees[a]); }
    }
    ImGui::PopID(); return re;
}
// the drawing tools of the tab: line, square, circle, polygon, brush, figure stamps
static void PlantsToolsUI() {
    const char* nm[6] = { T("Линия"), T("Квадрат"), T("Круг"), T("Многоугольник"), T("Кисть"), T("Фигуры") };
    const int tool[6] = { 1, 0, 0, 1, 2, 0 }, shape[6] = { 3, 1, 2, 0, 0, 4 };
    ImGui::BeginDisabled(!eng::Ready());
    for (int t = 0; t < 6; ++t) {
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
    if (g_plTool == 5) {   // the figure stamp: which, how big, how turned
        const char* st[8] = { T("круг"), T("кольцо"), T("квадрат"), T("треугольник"), T("звезда"), T("сердце"), T("ромб"), T("шестиугольник") };
        const char* gr[7]; for (int k = 0; k < 7; ++k) gr[k] = T(kPlFigGroups[k]);
        ImGui::SetNextItemWidth(FitW(200)); if (ImGui::Combo(NL(T("группа фигур")), &g_plFigGroup, gr, 7)) { re = true;
            if (g_plFigGroup == 0) g_plStamp = 0; else if (g_plFigGroup == kPlGroupPics) g_plStamp = 1000;
            else for (int k = 0; k < kPlFigN; ++k) if (kPlFigs[k].group == g_plFigGroup) { g_plStamp = 100 + k; break; } }
        if (g_plFigGroup == kPlGroupPics) {   // pictures from the folder
            static std::vector<std::wstring> pics; static DWORD lastScan = 0;
            if (GetTickCount() - lastScan > 3000) { lastScan = GetTickCount(); pics = PlPictures(); }
            auto u8 = [](const std::wstring& w) { char b[512]; int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, b, sizeof(b), nullptr, nullptr); return n > 0 ? std::string(b) : std::string(); };
            ImGui::SetNextItemWidth(FitW(200));
            if (ImGui::BeginCombo(NL(T("картинка")), g_plPicName.empty() ? T("— выберите —") : u8(g_plPicName).c_str())) {
                for (auto& f : pics) if (ImGui::Selectable(u8(f).c_str(), f == g_plPicName)) { g_plPicName = f; g_plStamp = 1000; re = true; }
                ImGui::EndCombo();
            }
            FlowSameLine(BtnW(T("Открыть папку"), true)); if (ImGui::SmallButton(T("Открыть папку"))) ShellExecuteW(nullptr, L"open", PlPicDir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            if (pics.empty()) ImGui::TextWrapped("%s", T("Положите картинки (PNG, JPG, BMP) в папку DistrictPlannerPictures рядом с игрой: тёмные линии, красные, жёлтые, зелёные, синие и серые места станут разными растениями, белый фон — пусто."));
            if (!g_plPicName.empty()) { if (void* ic = LoadIconTexture(PlPicDir() + g_plPicName)) ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(120, 120)); }
        } else {
            const char* cur = g_plStamp < 100 ? st[std::clamp(g_plStamp, 0, 7)] : T(kPlFigs[std::clamp(g_plStamp - 100, 0, kPlFigN - 1)].name);
            ImGui::SetNextItemWidth(FitW(200));
            if (ImGui::BeginCombo(NL(T("фигура")), cur, ImGuiComboFlags_HeightLarge)) {
                if (g_plFigGroup == 0) { for (int k = 0; k < 8; ++k) if (ImGui::Selectable(st[k], g_plStamp == k)) { g_plStamp = k; re = true; } }
                else for (int k = 0; k < kPlFigN; ++k) if (kPlFigs[k].group == g_plFigGroup && ImGui::Selectable(T(kPlFigs[k].name), g_plStamp == 100 + k)) { g_plStamp = 100 + k; re = true; }
                ImGui::EndCombo();
            }
        }
        if (g_plStamp >= 100) {
            ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderInt(NL(T("детализация, клеток")), &g_plDetail, 24, 200);
            ImGui::SetItemTooltip("%s", T("На сколько клеток делится фигура по длинной стороне. Больше — тоньше линии и детали (поставьте расстояние между растениями поменьше)."));
            const PlMask& f = PlCurMask();   // the figure as it will be planted, in its colours
            if (f.W > 0) { const float px = std::min(4.0f, 160.0f / std::max(f.W, f.H)); ImVec2 p = ImGui::GetCursorScreenPos(); ImDrawList* wl = ImGui::GetWindowDrawList();
                wl->AddRectFilled(p, ImVec2(p.x + f.W * px, p.y + f.H * px), IM_COL32(235, 225, 200, 255));
                for (int y = 0; y < f.H; ++y) for (int x = 0; x < f.W; ++x) if (int k = f.at(x, y)) wl->AddRectFilled(ImVec2(p.x + x * px, p.y + y * px), ImVec2(p.x + (x + 1) * px, p.y + (y + 1) * px), g_plStamp == 1000 ? kPlClassCol[k] : IM_COL32(52, 110, 56, 255));
                ImGui::Dummy(ImVec2(f.W * px, f.H * px)); }
            if (g_plStamp == 1000 && f.W > 0) {   // a plant for each colour the picture has
                bool has[7] = {}; for (auto k : f.c) has[k] = true;
                for (int k = 1; k < 7; ++k) if (has[k]) {
                    ImGui::PushID(k); ImVec2 p = ImGui::GetCursorScreenPos(); ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + 3), ImVec2(p.x + 14, p.y + 17), kPlClassCol[k], 3); ImGui::Dummy(ImVec2(14, 18)); FlowSameLine();
                    std::vector<std::string> sel; if (!g_plClassPlant[k].empty()) sel.push_back(g_plClassPlant[k]);
                    char lab[96]; snprintf(lab, sizeof(lab), "%s", T(kPlClassName[k]));
                    if (PlantPicker(NL(lab), sel, T("авто"))) { g_plClassPlant[k] = sel.empty() ? std::string() : sel.back(); re = true; }
                    ImGui::PopID();
                }
            }
        }
        ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderFloat(NL(T("размер фигуры, м")), &g_plStampSize, 6, 200, "%.0f");
        ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderFloat(NL(T("поворот фигуры, °")), &g_plStampRot, -180, 180, "%.0f");
    }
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
    re |= PlMixUI(NL(T("виды")), g_plMix, T("авто — смесь деревьев"));
    if (g_plTool != 0 && g_plMode == 2) {   // the edge apart: its own plants and spacing
        re |= ImGui::Checkbox(T("край отдельно (свои растения и шаг по периметру)"), &g_plEdgeSep);
        if (g_plEdgeSep) {
            ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderFloat(NL(T("шаг по краю, м")), &g_plStepEdge, 1.5f, 30, "%.1f");
            re |= PlMixUI(NL(T("растения по краю")), g_plMixEdge, T("авто — как внутри"));
        }
    }
    static size_t lastZone = 0; if (g_plZone.size() != lastZone) { lastZone = g_plZone.size(); re = true; }
    static V3 lastFirst{}; if (!g_plZone.empty() && (g_plZone[0].x != lastFirst.x || g_plZone[0].z != lastFirst.z)) { lastFirst = g_plZone[0]; re = true; }
    if (re) PlGenerate();
    if (g_plZone.size() < 2 && !(g_plTool == 5 && !g_plZone.empty())) ImGui::TextDisabled("%s", T("Нарисуйте линию или фигуру кнопками выше (Фигуры — клик на карте ставит выбранную фигуру)."));
    if (!g_plNote.empty()) ImGui::TextWrapped("%s", g_plNote.c_str());
    ImGui::BeginDisabled(g_plPts.empty() || eng::InstantBusy() || !eng::InstantSupported());
    if (ImGui::Button(T("Посадить"), ImVec2(220, 0))) PlantsBuild();
    ImGui::EndDisabled();
    FlowSameLine(BtnW(T("Сбросить"), false));
    if (ImGui::Button(T("Сбросить"), ImVec2(120, 0))) { g_plZone.clear(); g_plPts.clear(); g_plKinds.clear(); g_plNote.clear(); }
}

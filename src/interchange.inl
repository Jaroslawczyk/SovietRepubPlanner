// ===== Road interchanges (user, 2026-11-30: "butterfly and other interchanges, at angles, straight, stretched - a tab of
// their own where you build one where needed, or the route sets them by itself") =====
// Included into ui.cpp after transport.inl (uses its road / bridge kinds and the instant build).
//
// What the game takes (in-game experiment 2026-11-30, flag DistrictPlanner.overtest): a road over a road = embankment
// ramps up to the height, then a road bridge piece (type 10) at that height over the lower road. At 10 m over an
// asphalt road the bridge was built (ramps 140 m, 7 %); at 7 m it was refused; a bridge piece from ground to ground
// across the road was refused.
// Every place where two of our roads meet is a node: the road there is built in pieces cut at it, and a ramp starts on
// a road (a piece starting in the middle of a built road splits it into a T) or ends on a node (a piece ending in a
// road's middle is refused). Curved ramps are chains of arc pieces (curve = true continues the tangent of the piece
// before it), each leg between two waypoints a biarc - the same as the rail routes.

// (the kinds and what the game cannot take: docs/interchanges.md, research 2026-12-10)
enum { IC_CLOVER, IC_PARCLO, IC_DIAMOND, IC_T, IC_ROUND, IC_TRUMPET, IC_PARCLO_B, IC_HALFDIAMOND, IC_CLOVERDIAG, IC_STAR5, IC_STAR6,
    IC_CROSS, IC_ROUND3, IC_ROUND5, IC_ROUND6, IC_OVERPASS, IC_STAR3, IC_STAR4, IC_DUMBBELL, IC_RING3, IC_N };
// the icon grid in groups (user 2026-12-11: "sort the list into categories, easier to choose"), simple to complex
struct IcGroup { const char* name; std::vector<int> kinds; };
static const std::vector<IcGroup> kIcGroups = {
    { "В одном уровне", { IC_CROSS, IC_T, IC_ROUND3, IC_ROUND, IC_ROUND5, IC_ROUND6 } },
    { "Путепровод и ромбы", { IC_OVERPASS, IC_HALFDIAMOND, IC_DIAMOND, IC_DUMBBELL } },
    { "Кольцо и путепровод", { IC_STAR3, IC_STAR4, IC_STAR5, IC_STAR6 } },
    { "Примыкание без пересечений", { IC_TRUMPET } },
    { "Клеверы", { IC_PARCLO, IC_PARCLO_B, IC_CLOVERDIAG, IC_CLOVER } },
    { "Сложные (три уровня)", { IC_RING3 } },
};
static bool IcRingKind(int t) { return t == IC_ROUND || t == IC_ROUND3 || t == IC_ROUND5 || t == IC_ROUND6 || t == IC_STAR3 || t == IC_STAR4 || t == IC_STAR5 || t == IC_STAR6; }
static const char* kIcName[IC_N] = { "клеверный лист («бабочка»)", "полуклеверный лист", "ромб", "Т-образная", "кольцо", "труба",
    "полуклеверный лист (петли с другой стороны)", "полуромб", "диагональный клевер (петли + ромб)",
    "кольцо с путепроводом, 5 сторон", "кольцо с путепроводом, 6 сторон",
    "перекрёсток", "кольцо на 3 дороги", "кольцо на 5 дорог", "кольцо на 6 дорог", "путепровод без съездов",
    "кольцо-Т с путепроводом", "двухуровневое кольцо", "гантель (ромб с двумя кольцами)", "кольцо в три уровня" };
static const char* kIcTip[IC_N] = {
    "Главная дорога внизу, вторая — над ней по мосту; четыре петли и четыре внешних съезда: все повороты без пересечений.",
    "Как «бабочка», но петли и съезды только с одной стороны второй дороги — вдвое меньше места.",
    "Вторая дорога по мосту над главной, четыре прямых съезда к ней ромбом; на концах съездов — перекрёстки.",
    "Вторая дорога примыкает к главной в одном уровне, два плавных съезда-уширения по сторонам.",
    "Круговое движение в одном уровне: кольцо и четыре въезда (две дороги под заданным углом).",
    "Вторая дорога примыкает к главной без пересечений в одном уровне: левый поворот — по мосту над главной и полупетлёй назад, правый — плавным съездом.",
    "Как полуклеверный лист, но петли и съезды с другой стороны второй дороги.",
    "Вторая дорога по мосту над главной, два съезда только с одной стороны — как половина ромба.",
    "Петли в двух противоположных четвертях, в двух других — прямые съезды ромбом; меньше места, чем у «бабочки».",
    "Пять дорог: главная идёт по мосту над кольцом, три другие примыкают к кольцу; четыре съезда с главной на кольцо.",
    "Шесть дорог (через 60°): главная по мосту над кольцом, четыре другие примыкают к кольцу; четыре съезда с главной на кольцо.",
    "Две дороги пересекаются в одном уровне, в одном узле — самая компактная.",
    "Круговое движение в одном уровне: главная дорога проходит через кольцо, вторая примыкает к нему с одной стороны.",
    "Круговое движение в одном уровне на пять дорог (через 72°).",
    "Круговое движение в одном уровне на шесть дорог (через 60°).",
    "Вторая дорога проходит над главной по мосту, без съездов между ними.",
    "Главная дорога по мосту над кольцом, вторая примыкает к кольцу с одной стороны; четыре съезда с главной на кольцо.",
    "Главная дорога по мосту над большим кольцом, вторая дорога проходит через кольцо; четыре съезда с главной на кольцо.",
    "Как ромб, но на концах съездов вместо перекрёстков два малых кольца на второй дороге.",
    "Главная дорога внизу, кольцо над ней на 10 м, вторая дорога над кольцом на 20 м; восемь съездов на кольцо — все повороты без светофоров и пересечений." };
static bool g_icPick = false, g_icPlaced = false, g_icExisting = true, g_icDual = false;
static bool g_icMainDual = false;
static int g_icKind = -1;                      // road kind of the interchange (-1: as the route's)
static bool g_icOneWay = false; static int g_icOneWayKind = 0;   // one-way pieces: 0 one-lane road, 1 two-lane with the flag             // the main road a pair of parallel roads too
static float g_icDualD = 45;                   // axis distance of the two lines of a dual second road (at 30 m the side slopes of the two embankments overlapped - one refused; 45 m built all, in game 2026-11-30)
static int g_icType = IC_CLOVER;
static float g_icAngle = 90, g_icStretch = 1.0f, g_icRadius = 40, g_icDir = 0, g_icHeight = 10;
static V3 g_icC{};
static std::string g_icNote;
struct IcV { float x, z; };
// the built main road (user 2026-12-04: the plan stood straight beside a built curved dual road - "adapt to what is
// already built"): its axis traced from the centre either way (arc length 0 at the centre), and the distance between
// its two lines when it is a pair (0: not detected - the slider's distance)
static std::vector<IcV> g_icAxis; static std::vector<float> g_icAxisS; static float g_icMainD = 0; static bool g_icMainOneLane = false;   // the built main road is one-lane (type 8)
struct IcPiece { V3 a, b; float ha = 0, hb = 0; bool bridge = false, curve = false; int road = 0; IcV flow{ 0, 0 }; int mainEnd = 0; bool arm = false; };   // arm: a plain road leaving the design (not in its footprint)   // mainEnd: 1 a, 2 b on a built main road   // flow: traffic direction of a one-way piece (0: both ways)   // road: 0 main, 1 second, 2 ramp, 3 ring
// Rail junctions (user, 2026-12-01: "the same for rail - the ones rail has"): a flyover (one line over the other on a
// rail bridge, no track between them), a branch (one switch off the main line) and a triangle (wye: two switches,
// both directions of the main line into the branch)
enum { IR_CROSS, IR_BRANCH, IR_WYE, IR_N };
static const char* kIrName[IR_N] = { "ж/д путепровод (пересечение в двух уровнях)", "ж/д ответвление (стрелка)", "ж/д треугольник" };
static const char* kIrTip[IR_N] = {
    "Вторая линия идёт над главной по ж/д мосту, подъёмы по 3 %; путей между ними нет.",
    "От главной линии стрелкой отходит ветка по дуге заданного радиуса.",
    "Две стрелки: поезда с обеих сторон главной линии въезжают на ветку, треугольник путей." };
static bool g_icRail = false;
static int g_icRType = IR_BRANCH, g_icSize = 1;
static float g_icRRadius = 250;
// sizes: loop radius / stretch for roads, curve radius for rail (small / medium / large)
// four sizes (user 2026-12-04: "make the small ones smaller; the small become medium, the medium large, the large huge")
static const int kIcSizeN = 4;
static const float kIcSizeR[4] = { 20, 25, 40, 60 }, kIcSizeSt[4] = { 0.45f, 0.6f, 1.0f, 1.4f }, kIcSizeGrade[4] = { 0.12f, 0.11f, 0.09f, 0.07f }, kIcSizeRail[4] = { 120, 150, 250, 400 };
static const char* kIcSizeName[4] = { "малая", "средняя", "большая", "огромная" };
static void IcSetSize(int k) { g_icSize = k; g_icRadius = kIcSizeR[k]; g_icStretch = kIcSizeSt[k]; g_icRRadius = kIcSizeRail[k]; }
static std::vector<IcPiece> g_icPieces;
static float g_icReach = 0;
static float g_icBh = 0;                         // test: bridge half length override
static float g_icDmOv[2] = { -1, -1 };          // diamond: ramp start on the main road, side -1 / +1 (a node of a built road)                      // how far from the centre the outer ramps reach the roads

static IcV icAdd(IcV a, IcV b, float k = 1) { return { a.x + b.x * k, a.z + b.z * k }; }
static float icDot(IcV a, IcV b) { return a.x * b.x + a.z * b.z; }
static float icLen(IcV a) { return hypotf(a.x, a.z); }
static IcV icNorm(IcV a) { float l = std::max(1e-4f, icLen(a)); return { a.x / l, a.z / l }; }
static V3 icW(IcV p) { V3 w{ p.x, 0, p.z }; w.y = eng::TerrainHeight(w.x, w.z); return w; }

// the shortest arc - straight - arc (Dubins CSC) from P0 heading t0 to P1 heading t1 with turns of radius R, as the user
// draws a ramp in the game (2026-12-04: "look how evenly I did it - one arc, a straight, one arc - not in pieces"):
// points with curve flags appended after P0 (arcs in pieces of 60 m at most, each an exact arc of R); false if none
static bool IcCsc(IcV P0, IcV t0, IcV P1, IcV t1, float R, std::vector<std::pair<IcV, char>>& pts) {
    auto nrm = [](IcV u) { return IcV{ -u.z, u.x }; };
    auto turn = [](float from, float to, int s) { float d = s * (to - from); while (d < 0) d += 2 * kPi; while (d >= 2 * kPi) d -= 2 * kPi; return d; };
    t0 = icNorm(t0); t1 = icNorm(t1);
    float best = 1e18f; int bs0 = 0, bs1 = 0; float bphi = 0, bL = 0, ba0 = 0, ba1 = 0;
    for (int s0 : { 1, -1 }) for (int s1 : { 1, -1 }) {
        IcV c0 = icAdd(P0, nrm(t0), R * s0), c1 = icAdd(P1, nrm(t1), R * s1);
        IcV v{ c1.x - c0.x, c1.z - c0.z }; const float vl = icLen(v), k = R * (s1 - s0);
        if (vl < fabsf(k) + 1e-3f) continue;
        const float L = sqrtf(vl * vl - k * k), phi = atan2f(v.z, v.x) - atan2f(k, L);
        const float a0 = turn(atan2f(t0.z, t0.x), phi, s0), a1 = turn(phi, atan2f(t1.z, t1.x), s1);
        const float len = R * (a0 + a1) + L;
        if (a0 > 3.5f || a1 > 3.5f) continue;   // (a turn over 200 deg in one arc is a loop round - the cloverleaf ramps circled: 143 refused)
        if (len < best) { best = len; bs0 = s0; bs1 = s1; bphi = phi; bL = L; ba0 = a0; ba1 = a1; }
    }
    if (best > 1e17f) return false;
    const IcV u{ cosf(bphi), sinf(bphi) };
    const IcV c0 = icAdd(P0, nrm(t0), R * bs0), c1 = icAdd(P1, nrm(t1), R * bs1);
    const IcV T1 = icAdd(c1, nrm(u), -bs1 * R);
    auto arc = [&](IcV c, IcV from, int s, float ang, bool last) {
        if (ang * R < 8) { if (last) pts.push_back({ P1, 0 }); return; }   // (a turn under 8 m: left out)
        const float b0 = atan2f(from.z - c.z, from.x - c.x); const int n = std::max(1, (int)ceilf(ang * R / 60));
        for (int q = 1; q <= n; ++q) { float b = b0 + s * ang * q / n; pts.push_back({ last && q == n ? P1 : IcV{ c.x + cosf(b) * R, c.z + sinf(b) * R }, 1 }); }
    };
    arc(c0, P0, bs0, ba0, false);
    if (bL > 1) { int n = std::max(1, (int)ceilf(bL / 150)); IcV T0 = pts.empty() ? P0 : pts.back().first;
        for (int q = 1; q <= n; ++q) pts.push_back({ q == n ? T1 : IcV{ T0.x + (T1.x - T0.x) * q / n, T0.z + (T1.z - T0.z) * q / n }, 0 }); }
    arc(c1, T1, bs1, ba1, true);
    return true;
}
// a ramp from P0 (direction t0) to P1 (direction t1): a 12 m straight off the road, then a biarc per leg through the
// waypoints (point, direction); heights h0 -> h1 along the length
struct IcWay { IcV p, t; };
static void IcRamp(std::vector<IcWay> way, float h0, float h1, std::vector<IcPiece>& out, bool straightOnly = false, bool turnStart = true, float Rturn = 50, float endStub = 40, bool csc = true) {
    if (way.size() < 2) return;
    if (straightOnly) {   // one straight piece node to node (a diamond ramp meets both roads at 45 deg or more anyway)
        IcPiece p; p.a = icW(way.front().p); p.b = icW(way.back().p); p.road = 2; p.ha = h0; p.hb = h1; out.push_back(p); return;
    }
    // a ramp leaves its road and joins the other at 50 deg, to the side it goes: one laid along the road lay on top of
    // it, one at 20 deg was refused too (the game takes a junction at 45 deg or more - in game 2026-11-30)
    auto rot = [](IcV t, float a) { return IcV{ t.x * cosf(a) - t.z * sinf(a), t.x * sinf(a) + t.z * cosf(a) }; };
    auto cross = [](IcV a, IcV b) { return a.x * b.z - a.z * b.x; };
    const float kOff = 55 * kPi / 180;   // (user 2026-12-04: obtuse stubs; a node takes 35 deg, a 7 m embankment 55)
    {   IcV t0 = icNorm(way[0].t), nx{ way[1].p.x - way[0].p.x, way[1].p.z - way[0].p.z };
        if (turnStart) way[0].t = rot(t0, cross(t0, nx) >= 0 ? kOff : -kOff);   // (not when the ramp continues a road's end)
        IcV& L = way.back().p; IcV t1 = icNorm(way.back().t), pv{ way[way.size() - 2].p.x - L.x, way[way.size() - 2].p.z - L.z };
        way.back().t = rot(t1, cross(t1, pv) >= 0 ? -kOff : kOff); }
    std::vector<std::pair<IcV, char>> pts;              // point, curve flag of the piece ending there
    pts.push_back({ way[0].p, 0 });
    if (turnStart) {   // (a ramp continuing a road's end needs no straight: the trumpet loop's 25 m straight left a 15 m radius to its bottom - refused)
        IcV s1 = icAdd(way[0].p, way[0].t, 35); pts.push_back({ s1, 0 });
        way[0].p = s1; }
    // and a 25 m straight into the other road at the same angle (a curve meeting it there made a sharp bend - refused)
    IcWay endW = way.back(); way.back().p = icAdd(endW.p, endW.t, -endStub);   // 25 m: the arc before it ended 19 m off the road axis - refused
    for (size_t k = 0; k + 1 < way.size(); ++k) {
        IcV P0 = way[k].p, P1 = way[k + 1].p, t0 = icNorm(way[k].t), t1 = icNorm(way[k + 1].t);
        if (csc) {   bool done = false;   // arc - straight - arc of a wide radius (narrower only when it does not fit)
            for (float R = Rturn; R >= 25 && !done; R *= 0.75f) { std::vector<std::pair<IcV, char>> q; if (IcCsc(P0, t0, P1, t1, R, q)) { pts.insert(pts.end(), q.begin(), q.end()); done = true; } }
            if (done) continue; }
        IcV v{ P1.x - P0.x, P1.z - P0.z }; float vv = icDot(v, v);
        IcV ts{ t0.x + t1.x, t0.z + t1.z }; float b = icDot(v, ts), a = 2 * (icDot(t0, t1) - 1);
        float d = fabsf(a) < 1e-5f ? (b > 1e-4f ? vv / (2 * b) : -1) : (b - sqrtf(std::max(0.0f, b * b - a * vv))) / a;
        // an arc from A (direction ta) to B, in pieces of 70 m at most along its circle (a 200 m arc piece was refused)
        auto arcTo = [&](IcV A, IcV ta, IcV B) {
            IcV c{ B.x - A.x, B.z - A.z }; float cr = cross(ta, c), cl2 = icDot(c, c);
            if (fabsf(cr) < 1e-3f) { pts.push_back({ B, 1 }); return; }
            float R = cl2 / (2 * cr);                               // signed: centre to the left of ta when > 0
            IcV O{ A.x - ta.z * R, A.z + ta.x * R };
            float a0 = atan2f(A.z - O.z, A.x - O.x), a1 = atan2f(B.z - O.z, B.x - O.x), da = a1 - a0;
            if (R > 0) { while (da <= 0) da += 2 * kPi; } else { while (da >= 0) da -= 2 * kPi; }
            int n = std::max(1, (int)ceilf(fabsf(da * R) / 70));
            for (int q = 1; q <= n; ++q) { float a = a0 + da * q / n; pts.push_back({ q == n ? B : IcV{ O.x + cosf(a) * fabsf(R), O.z + sinf(a) * fabsf(R) }, 1 }); }
        };
        if (d > 0.5f && d < sqrtf(vv)) {
            IcV Q0 = icAdd(P0, t0, d), Q1 = icAdd(P1, t1, -d); IcV J{ (Q0.x + Q1.x) / 2, (Q0.z + Q1.z) / 2 };
            arcTo(P0, t0, J); arcTo(J, icNorm({ Q1.x - Q0.x, Q1.z - Q0.z }), P1);
        } else pts.push_back({ P1, (char)(k > 0) });
    }
    pts.push_back({ endW.p, 0 });
    // pieces under 15 m are merged into the next one (the game refuses arcs under 14 m, in game 2026-11-30)
    for (size_t k = 1; k + 1 < pts.size();) {
        float l = icLen({ pts[k].first.x - pts[k - 1].first.x, pts[k].first.z - pts[k - 1].first.z });
        if (l < 15 && k >= 3 && pts[k + 1].second == 0 && pts[k].second == 1 && pts[k - 1].second == 1) pts.erase(pts.begin() + k - 1);
            // (before the final straight the short arc joins the arc before it: merged forward, the straight into the
            // road became an arc - refused, small cloverleaf in game 2026-12-01)
        else if (l < 15 && k >= 2) { pts.erase(pts.begin() + k); pts[k].second = 1; } else ++k;
    }
    float total = 0; std::vector<float> at{ 0 };
    for (size_t k = 1; k < pts.size(); ++k) { total += icLen({ pts[k].first.x - pts[k - 1].first.x, pts[k].first.z - pts[k - 1].first.z }); at.push_back(total); }
    for (size_t k = 1; k < pts.size(); ++k) {
        IcPiece p; p.a = icW(pts[k - 1].first); p.b = icW(pts[k].first); p.curve = pts[k].second != 0; p.road = 2;
        p.ha = h0 + (h1 - h0) * at[k - 1] / std::max(1.0f, total); p.hb = h0 + (h1 - h0) * at[k] / std::max(1.0f, total);
        out.push_back(p);
    }
}

// a straight road through C along dir, cut at the given distances (nodes), with a height profile and bridge stretch
static void IcLine(IcV C, IcV dir, float from, float to, std::vector<float> cuts, std::function<float(float)> h, float bridgeHalf, int road, std::vector<IcPiece>& out, std::vector<float> extraCuts = {}) {
    cuts.push_back(from); cuts.push_back(to);
    if (bridgeHalf > 0) for (float q : { -bridgeHalf, bridgeHalf }) if (q > from && q < to) cuts.push_back(q);
    for (float q : extraCuts) if (q > from && q < to) cuts.push_back(q);
    std::sort(cuts.begin(), cuts.end());
    // pieces of 150 m at most (a 295 m embankment piece was refused, in game 2026-11-30)
    for (size_t k = 1, n0 = cuts.size(); k < n0; ++k) if (cuts[k] - cuts[k - 1] > 150) { int n = (int)ceilf((cuts[k] - cuts[k - 1]) / 150); float a = cuts[k - 1], b = cuts[k]; for (int q = 1; q < n; ++q) cuts.push_back(a + (b - a) * q / n); }
    std::sort(cuts.begin(), cuts.end());
    std::vector<float> c2;
    for (float q : cuts) if (q >= from - 0.01f && q <= to + 0.01f && (c2.empty() || q - c2.back() >= 10)) c2.push_back(q);
    for (size_t k = 1; k < c2.size(); ++k) {
        IcPiece p; p.road = road;
        p.a = icW(icAdd(C, dir, c2[k - 1])); p.b = icW(icAdd(C, dir, c2[k]));
        p.ha = h(c2[k - 1]); p.hb = h(c2[k]);
        float mid = (c2[k - 1] + c2[k]) / 2;
        p.bridge = bridgeHalf > 0 && fabsf(mid) < bridgeHalf;
        out.push_back(p);
    }
}

static void IcGenerateRail() {
    const float th = g_icAngle * kPi / 180, a0 = g_icDir * kPi / 180;
    IcV C{ g_icC.x, g_icC.z }, m{ cosf(a0), sinf(a0) }, s{ cosf(a0 + th), sinf(a0 + th) };
    const float R = g_icRRadius;
    auto zero = [](float) { return 0.0f; };
    int nArcs = 0;
    // an arc of radius R from A (direction t, turning to the side sg: +1 left) through the angle sw, in pieces of 40 m at
    // most; every piece curve = true (the first one starts on the built track and takes its tangent - a switch)
    auto arc = [&](IcV A, IcV t, float sg, float sw, std::vector<IcPiece>& out, bool endJoin = false) {
        IcV nL{ -t.z * sg, t.x * sg }, O = icAdd(A, nL, R);
        // the switch: a branch starts on a joint of the track's pieces (from a piece's middle all were refused) and its
        // first piece ends 18 m off the track at least (an end ~12 m off is pulled onto the track - refused; v0.91)
        // the same where the arc ends on another track (the triangle's second arc): its last piece starts 18 m off it
        const float phS = acosf(std::max(-1.0f, 1 - 18 / R));
        const float ph0 = std::min(sw, phS), ph1 = endJoin ? std::min(sw - ph0, phS) : 0;
        std::vector<float> phs{ ph0 };
        const float mid = sw - ph0 - ph1; int nm = mid > 1e-3f ? std::max(1, (int)ceilf(R * mid / 40)) : 0;
        for (int q = 1; q <= nm; ++q) phs.push_back(ph0 + mid * q / nm);
        if (ph1 > 1e-3f) phs.push_back(sw);
        const int n = (int)phs.size();
        IcV P = A;
        for (int q = 1; q <= n; ++q) {
            float ph = phs[q - 1]; IcV u{ A.x - O.x, A.z - O.z };
            float c = cosf(ph * sg), sn = sinf(ph * sg);
            IcV Q{ O.x + u.x * c - u.z * sn, O.z + u.x * sn + u.z * c };
            IcPiece pc; pc.a = icW(P); pc.b = icW(Q); pc.curve = true; pc.road = 2; out.push_back(pc); P = Q;
        }
        ++nArcs;
        return P;
    };
    const float sgS = (m.x * s.z - m.z * s.x) >= 0 ? 1.0f : -1.0f;      // the branch goes to the left of m when > 0
    std::vector<IcPiece> arcs;
    float mainExt = 300;
    if (g_icRType == IR_CROSS) {
        const float H = g_icHeight, Bh = 45, Lr = H / 0.03f;             // rail climbs 3 % (the route keeps under 3.5 %)
        auto hS = [&](float q) { float d = fabsf(q); return d <= Bh ? H : d < Bh + Lr ? H * (1 - (d - Bh) / Lr) : 0.0f; };
        const float ext = Bh + Lr + 80;
        IcLine(C, s, -ext, ext, {}, hS, Bh, 1, g_icPieces, { -(Bh + Lr), Bh + Lr });
        mainExt = 250;
        if (!g_icExisting) IcLine(C, m, -mainExt, mainExt, {}, zero, 0, 0, g_icPieces);
    } else if (g_icRType == IR_BRANCH) {
        IcV E = arc(C, m, sgS, th, arcs);
        IcV dir = s;                                                     // the branch line straight on from the arc's end
        IcPiece st; st.a = icW(E); st.b = icW(icAdd(E, dir, 150)); st.curve = true; st.road = 2; arcs.push_back(st);
        IcPiece st2; st2.a = st.b; st2.b = icW(icAdd(E, dir, 300)); st2.curve = true; st2.road = 2; arcs.push_back(st2);
        mainExt = std::max(300.0f, R * sinf(th) + 150);
        if (!g_icExisting) IcLine(C, m, -mainExt, mainExt, { 0 }, zero, 0, 0, g_icPieces);   // the switch on a joint of pieces
    } else {   // triangle: arc 1 from the main line heading +m turns th into the branch, arc 2 heading -m turns pi - th
        const float t1 = R * tanf(th / 2), t2 = R * tanf((kPi - th) / 2);
        IcV A1 = icAdd(C, m, -t1), A2 = icAdd(C, m, t2);
        IcV B1 = arc(A1, m, sgS, th, arcs, t1 > t2 + 10);
        IcV B2 = arc(A2, { -m.x, -m.z }, -sgS, kPi - th, arcs, t2 > t1 + 10);
        // the branch line from the nearer arc end outward, a node where the other arc ends
        const float qn = std::min(t1, t2), qf = std::max(t1, t2);
        std::vector<float> cuts; if (qf - qn > 10) cuts.push_back(qf);
        IcLine(C, s, qn, qf + 300, cuts, zero, 0, 1, g_icPieces);
        (void)B1; (void)B2;
        mainExt = std::max(t1, t2) + 250;
        if (!g_icExisting) IcLine(C, m, -mainExt, mainExt, { -t1, t2 }, zero, 0, 0, g_icPieces);   // the switches on joints of pieces
    }
    g_icPieces.insert(g_icPieces.end(), arcs.begin(), arcs.end());
    int nBridge = 0; for (auto& p : g_icPieces) nBridge += p.bridge;
    char b[200]; snprintf(b, sizeof(b), T("%s: %d кусков, дуг %d, мостов %d"), T(kIrName[g_icRType]), (int)g_icPieces.size(), nArcs, nBridge);
    g_icNote = b;
    Log("rail junction %d at %.0f %.0f dir %.0f angle %.0f radius %.0f: %d pieces, %d arcs, %d bridge pieces",
        g_icRType, C.x, C.z, g_icDir, g_icAngle, R, (int)g_icPieces.size(), nArcs, nBridge);
}

// ---- the ground under an interchange (user 2026-12-13: "adapt to the landscape, level only where there is no other way")
// A smooth surface over the design: the terrain itself where it is gentle, cut / filled where it is steeper than
// g_icGrade. The pieces' heights are above this surface and BuildBed levels the ground to them. Empty: the terrain
// itself (the route's own interchanges, which keep the route's grade).
static float g_icGrade = 3;                     // steepest ground under the interchange, %
struct IcSurface { float ox = 0, oz = 0, step = 10; int nx = 0, nz = 0; std::vector<float> y;
    float At(float x, float z) const {
        if (y.empty()) return eng::TerrainHeight(x, z);
        const float fx = std::clamp((x - ox) / step, 0.0f, nx - 1.001f), fz = std::clamp((z - oz) / step, 0.0f, nz - 1.001f);
        const int i = (int)fx, k = (int)fz; const float u = fx - i, v = fz - k;
        auto h = [&](int a, int b) { return y[b * nx + a]; };
        return (h(i, k) * (1 - u) + h(i + 1, k) * u) * (1 - v) + (h(i, k + 1) * (1 - u) + h(i + 1, k + 1) * u) * v; } };
static IcSurface g_icSurf;
// the user's own changes of the shape: joint of the design -> offset along / across the main road (kept through moves
// and turns, dropped when the kind or the size changes)
static std::map<int, IcV> g_icEdit; static std::string g_icEditKey;
static std::vector<IcV> g_icNodes, g_icNodesBase;   // the joints with / without the changes: the map handles
static bool g_icBuilt = false;                      // built as shown: only the frame handles stay
static int g_icHover = -1, g_icDrag = -1;           // handle: 0 centre, 1 main road, 2 second road, 3 size, 100 + joint

static void IcShape() {
    g_icSurf = IcSurface{};
    g_icPieces.clear();
    if (!g_icPlaced) return;
    if (g_icRail) { IcGenerateRail(); return; }
    const float th = g_icAngle * kPi / 180, a0 = g_icDir * kPi / 180;
    IcV C{ g_icC.x, g_icC.z }, m{ cosf(a0), sinf(a0) }, s{ cosf(a0 + th), sinf(a0 + th) };
    // The main road may be a pair too (user 2026-12-02: "two dual roads"): lines at -DM/2 / +DM/2 of its axis; the
    // second road's bridges then span both (Bh grows by the half distance measured along the second road)
    const bool mdual = g_icMainDual && !IcRingKind(g_icType) && g_icType != IC_RING3 && g_icType != IC_T && g_icType != IC_TRUMPET && g_icType != IC_CROSS;
    const float DM = mdual ? (g_icExisting && g_icMainD > 0 ? g_icMainD : g_icDualD) : 0;
    IcV nM{ -m.z, m.x };                                             // left of the main road
    const float sn = icDot(s, nM);                                   // sin of the crossing angle
    const float H = g_icHeight, Bh = (g_icBh > 0 ? g_icBh : 30) + DM / (2 * std::max(0.3f, fabsf(sn))), Lr = H / kIcSizeGrade[g_icSize];            // bridge half length (at +-20 m the embankment slope reached the road below - refused; +-30 built since the bed levels the ground, 2026-12-10; was 45), ramp length (7 %)
    const float r = g_icRadius, g = 16, st = g_icStretch;   // g: loop to road axis gap (road 12 m + ramp 8 m)
    auto hS = [&](float q) { float d = fabsf(q); return d <= Bh ? H : d < Bh + Lr ? H * (1 - (d - Bh) / Lr) : 0.0f; };
    auto zero = [](float) { return 0.0f; };
    // The second road may be a pair of parallel roads (user, 2026-11-30: "a parallel button - then 2 roads count, not
    // 1"): lines at -D/2 (side -1) and +D/2 (side +1) of its axis, each over the main road on its own bridge; a ramp
    // on one side of the second road joins the line on that side. Cs(side) = where the main road meets that line.
    const bool dual = g_icDual && !IcRingKind(g_icType) && g_icType != IC_DUMBBELL && g_icType != IC_RING3;
    const float D = dual ? g_icDualD : 0;
    IcV nS{ -s.z, s.x };                                             // left of the second road
    const float mn = icDot(m, nS);
    auto sideOf = [&](IcV e) { return dual ? (icDot(e, nS) >= 0 ? 1 : -1) : 0; };
    auto Cs = [&](int side) { return side == 0 || fabsf(mn) < 1e-3f ? C : icAdd(C, m, side * D / (2 * mn)); };
    std::map<int, std::vector<float>> cutMs, cutS; std::vector<IcPiece> ramps, ring3;
    auto sideM = [&](IcV e) { return mdual ? (icDot(e, nM) >= 0 ? 1 : -1) : 0; };
    // the corner of the main line on side sm and the second line on side sd
    auto Cq2 = [&](int sm, int sd) { IcV P = Cs(sd); if (sm && fabsf(sn) > 1e-3f) P = icAdd(P, s, sm * DM / (2 * sn)); return P; };
    auto onM = [&](IcV P, int sm) { return icAdd(P, nM, sm * DM / 2); };   // a point on the main axis moved onto line sm
    // one-way traffic (right-hand): a main line right of m (side -1) runs along m, the other back; the second road the
    // same along s; a ramp runs from the main road when it leaves it along that side's traffic, else from the second
    auto setFlow = [&](size_t n0, IcV f) { for (size_t k = n0; k < g_icPieces.size(); ++k) g_icPieces[k].flow = f; };
    auto rampFlow = [&](size_t r0, IcV t0, IcV e2) { const IcV dm = icDot(e2, nM) >= 0 ? IcV{ -m.x, -m.z } : m; const float sg = icDot(t0, dm) > 0 ? 1.0f : -1.0f;
        for (size_t k = r0; k < ramps.size(); ++k) ramps[k].flow = { (ramps[k].b.x - ramps[k].a.x) * sg, (ramps[k].b.z - ramps[k].a.z) * sg }; };
    auto cutSAt = [&](int side, IcV P) { IcV c = Cs(side); cutS[side].push_back(icDot({ P.x - c.x, P.z - c.z }, s)); };
    auto cutMAt = [&](IcV P, int sm = 0) { cutMs[sm].push_back(icDot({ P.x - C.x, P.z - C.z }, m)); };
    std::vector<int> sides = dual ? std::vector<int>{ -1, 1 } : std::vector<int>{ 0 };
    g_icReach = 0;
    int nRamps = 0;
    float mainExt = 0;
    if (g_icType == IC_CLOVER || g_icType == IC_PARCLO || g_icType == IC_PARCLO_B || g_icType == IC_CLOVERDIAG) {
        const float DmD = std::max(100 * st + D, std::max(24.0f, Bh + 25 + 15 * st) + 35), DsD = Bh + Lr + 30 * st + 45;   // (the diamond ramps' nodes 35 m clear of the loops' - at 2 m the pieces on both were refused)   // (+45: off the outer clover ramp ending on the same side - refused)   // diagonal clover: the diamond ramps
        // all loops first, then the outer ramps - each kept clear of every loop (one met a later quadrant's loop - refused)
        float loopOutQ[4] = {}, qBQ[4] = {}; IcV OcQ[4] = {}; float qoAll = -1;
        for (int pass = 0; pass < 2; ++pass) for (int i = -1; i <= 1; i += 2) for (int j = -1; j <= 1; j += 2) {
            if (g_icType == IC_PARCLO && j < 0) continue;
            if (g_icType == IC_PARCLO_B && j > 0) continue;
            IcV e1{ m.x * i, m.z * i }, e2{ s.x * j, s.z * j };
            const int sd = sideOf(e1), sm = sideM(e2); const IcV Cq = Cq2(sm, sd);
            if (g_icType == IC_CLOVERDIAG && i * j < 0 && pass == 0) continue;   // the other two quadrants: no loop, only the straight ramp (pass 1)
            float phi = acosf(std::clamp(icDot(e1, e2), -1.0f, 1.0f));     // the quadrant's angle
            // (an obtuse quadrant's loop 12 m further off the roads: 16 m from the second road's high embankment by the
            // bridge, their slopes met - 1 refused at a 69 deg crossing)
            const float gq = phi > 100 * kPi / 180 ? g + 12 : g;
            float R = std::max(25.0f, r * st), dc = (R + gq) / sinf(phi / 2);   // (the game's arc piece is 25 m at least)
            IcV bis = icNorm(icAdd(e1, e2)), O = icAdd(Cq, bis, dc);
            float tM = (R + gq) / tanf(phi / 2);                              // foot of the circle's centre on each road
            // The loop as on a real cloverleaf (user 2026-12-04, a photo: "even, neat, compact"): one circle of radius R
            // in the quadrant, touched by the two straight stubs - off the main road at 50 deg, into the second road at
            // 50 deg - so it is a straight, a single arc and a straight. The circle sits on the bisector, clear of both
            // roads; it moves along a road only as far as the stubs need (A 24 m from the corner, B past the bridge).
            const int qi = (i > 0) * 2 + (j > 0); float loopOut = loopOutQ[qi]; const float qBo = qBQ[qi];
            if (pass == 0) {
            const float sT = icDot({ -e1.z, e1.x }, e2) >= 0 ? 1.0f : -1.0f;   // the loop turns toward e2: +1 left
            auto rot = [](IcV t, float a) { return IcV{ t.x * cosf(a) - t.z * sinf(a), t.x * sinf(a) + t.z * cosf(a) }; };
            auto crs = [](IcV a, IcV b) { return a.x * b.z - a.z * b.x; };
            // symmetric (user 2026-12-04: "one loop a sausage, the other a circle"): both stubs start the same distance
            // from the corner, the circle's centre on the bisector, each stub a tangent from its road point to the circle -
            // the centre moves out only until the stubs meet the roads at 50 deg or more (the game's junctions)
            // The user's way (2026-12-04, measured in game: a piece meets a road's node at 35 deg or more, 20-30 refused):
            // a short stub off the road at an obtuse angle (45 deg to it), one arc of one radius, the same stub into the
            // other road - symmetric, the arc's centre on the bisector; its radius follows from the stubs (R = the point
            // where the stub's normal meets the bisector), the stubs start where the radius is the loop's or wider.
            const float bmin = std::max(24.0f, Bh + 25 + 15 * st), stub = 35, th = 55 * kPi / 180;   // (20 m stubs: the arc ran 14 m from the second road's embankment - refused)   // (Bh + 25: the 2 refusals of 2026-12-10 came from two loops starting in one raised node - now built toward it)
            const IcV d0 = rot(e1, sT * th), d1 = rot({ -e2.x, -e2.z }, -sT * th);
            const IcV n0{ -d0.z * sT, d0.x * sT };                       // toward the arc's centre
            float q = bmin, Rl = R;
            IcV A = icAdd(Cq, e1, q), Bn = icAdd(Cq, e2, q), T0 = A, T1 = Bn, Oc = O;
            for (q = bmin; q < bmin + 400; q += 5) {
                A = icAdd(Cq, e1, q); Bn = icAdd(Cq, e2, q); T0 = icAdd(A, d0, stub); T1 = icAdd(Bn, d1, -stub);
                const float den = crs(bis, n0); if (fabsf(den) < 1e-4f) break;
                Rl = -crs(bis, { T0.x - Cq.x, T0.z - Cq.z }) / den;
                if (Rl >= std::max(R, 30.0f)) break;
            }
            Oc = icAdd(T0, n0, Rl); R = Rl;
            float qA = q, qB = q;
            const bool obtuse = false; (void)tM;
            cutMAt(A, sm); cutSAt(sd, Bn);
            Log("interchange loop %d %d: phi %.0f stubs from %.0f m, centre %.0f m out on the bisector", i, j, phi * 180 / kPi, q, icDot({ Oc.x - Cq.x, Oc.z - Cq.z }, bis));
            std::vector<std::pair<IcV, char>> lp{ { A, 0 }, { T0, 0 } };
            {   float b0 = atan2f(T0.z - Oc.z, T0.x - Oc.x), b1 = atan2f(T1.z - Oc.z, T1.x - Oc.x), da = sT * (b1 - b0);
                while (da <= 0) da += 2 * kPi; while (da > 2 * kPi) da -= 2 * kPi;
                const int n = std::max(1, (int)ceilf(da * R / 60));
                for (int q = 1; q <= n; ++q) { float b = b0 + sT * da * q / n; lp.push_back({ q == n ? T1 : IcV{ Oc.x + cosf(b) * R, Oc.z + sinf(b) * R }, 1 }); } }
            lp.push_back({ Bn, 0 });
            loopOut = 0;   // how far the loop reaches out along the bisector (the outer ramp keeps clear of it)
            if (obtuse) {   // the circle through its points, biarcs between them (as before 2026-12-04)
                IcV nM2 = icNorm({ O.x - (Cq.x + e1.x * tM), O.z - (Cq.z + e1.z * tM) }), nS2 = icNorm({ O.x - (Cq.x + e2.x * tM), O.z - (Cq.z + e2.z * tM) });
                IcV PM = icAdd(O, nM2, -R), PS = icAdd(O, nS2, -R);
                float al0 = atan2f(PM.z - O.z, PM.x - O.x), al1 = atan2f(PS.z - O.z, PS.x - O.x);
                float ccw = (-sinf(al0)) * e1.x + cosf(al0) * e1.z > 0 ? 1.0f : -1.0f;
                float sweep = ccw > 0 ? al1 - al0 : al0 - al1; while (sweep <= 0) sweep += 2 * kPi;
                std::vector<IcWay> way{ { A, e1 } };
                int nSeg = std::max(2, (int)ceilf(sweep / (kPi / 3)));
                for (int k = 1; k < nSeg - 1; ++k) { float al = al0 + ccw * sweep * k / nSeg; IcV P = icAdd(O, { cosf(al), sinf(al) }, R); way.push_back({ P, { -sinf(al) * ccw, cosf(al) * ccw } }); }
                way.push_back({ Bn, { -e2.x, -e2.z } });
                size_t r0 = ramps.size(); IcRamp(way, 0, hS(icDot(icAdd(Bn, Cs(sd), -1), s)), ramps, false, true, R, 40, false); rampFlow(r0, e1, e2);
                for (size_t k = r0; k < ramps.size(); ++k) loopOut = std::max(loopOut, icDot({ ramps[k].b.x - Cq.x, ramps[k].b.z - Cq.z }, bis));
            } else
            {   size_t r0 = ramps.size(); float tot = 0; std::vector<float> at{ 0 };
                for (size_t k = 1; k < lp.size(); ++k) { tot += icLen({ lp[k].first.x - lp[k - 1].first.x, lp[k].first.z - lp[k - 1].first.z }); at.push_back(tot); }
                const float hB = hS(icDot(icAdd(Bn, Cs(sd), -1), s));   // (from the corner: 6.3 m instead of 3.8 on a dual main road - an 18 % piece, refused)
                for (size_t k = 1; k < lp.size(); ++k) {
                    IcPiece pc; pc.a = icW(lp[k - 1].first); pc.b = icW(lp[k].first); pc.curve = lp[k].second != 0; pc.road = 2;
                    pc.ha = hB * at[k - 1] / std::max(1.0f, tot); pc.hb = hB * at[k] / std::max(1.0f, tot); ramps.push_back(pc);
                }
                rampFlow(r0, e1, e2);
                for (size_t k = r0; k < ramps.size(); ++k) loopOut = std::max(loopOut, icDot({ ramps[k].b.x - Cq.x, ramps[k].b.z - Cq.z }, bis));
                loopOut = std::max(loopOut, icDot({ Oc.x - Cq.x, Oc.z - Cq.z }, bis) + R);
            }
            ++nRamps;
            loopOutQ[qi] = loopOut; qBQ[qi] = qB; OcQ[qi] = Oc;
            }
            if (pass == 0) continue;
            if (qoAll < 0) {   // one distance for the nodes of all four ramps, so the two quadrants at a road end share its node
                qoAll = 0;
                for (int ii = -1; ii <= 1; ii += 2) for (int jj = -1; jj <= 1; jj += 2) {
                    if ((g_icType == IC_PARCLO && jj < 0) || (g_icType == IC_PARCLO_B && jj > 0)) continue;
                    const IcV f1{ m.x * ii, m.z * ii }, f2{ s.x * jj, s.z * jj };
                    const float cbb = std::max(0.3f, cosf(acosf(std::clamp(icDot(f1, f2), -1.0f, 1.0f)) / 2)); const int qq = (ii > 0) * 2 + (jj > 0);
                    qoAll = std::max(qoAll, loopOutQ[qq] > 0 ? std::max(qBQ[qq] + 40, (loopOutQ[qq] + 20) / cbb) : 0.0f); }
                qoAll = 10 * ceilf(qoAll / 10); }
            // The outer ramp (user 2026-12-11: "symmetric, not different and big curves, not so many T junctions"): a
            // straight ramp at 45 deg to both roads (the chord of the quadrant), the same distance from the corner on
            // both roads, far enough out to clear the loop; the two quadrants on either side of a road share its node
            // (one cross junction instead of two T's 15 m apart). (Before: a circle round the loop with long tangents.)
            const IcV Ol = OcQ[qi];
            const float cb = std::max(0.3f, cosf(phi / 2));
            const float qo = qoAll; (void)cb; (void)qBo; (void)loopOut;   // the same in every quadrant
            IcV A2 = icAdd(Cq, e1, qo), B2 = icAdd(Cq, e2, qo); (void)Ol;
            const size_t nBefore = ramps.size();
            {   const float hB = hS(icDot(icAdd(B2, Cs(sd), -1), s));
                // an obtuse quadrant: the chord would meet the roads at less than 45 deg (35 at 110 deg: refused) - 30 m
                // stubs at 45 deg off both roads, the chord between their ends
                std::vector<IcV> way{ A2, B2 };
                if ((kPi - phi) / 2 < 44 * kPi / 180) {
                    const float sg = (e1.x * e2.z - e1.z * e2.x) >= 0 ? 1.0f : -1.0f, c45 = cosf(45 * kPi / 180), s45 = sinf(45 * kPi / 180);
                    const IcV u1{ e1.x * c45 - e1.z * s45 * sg, e1.z * c45 + e1.x * s45 * sg }, u2{ e2.x * c45 + e2.z * s45 * sg, e2.z * c45 - e2.x * s45 * sg };
                    way = { A2, icAdd(A2, u1, 30), icAdd(B2, u2, 30), B2 };
                }
                std::vector<float> at{ 0 }; for (size_t k = 1; k < way.size(); ++k) at.push_back(at.back() + icLen(icAdd(way[k], way[k - 1], -1)));
                for (size_t k = 1; k < way.size(); ++k) {
                    const float L = at[k] - at[k - 1]; const int n = std::max(1, (int)ceilf(L / 140));
                    for (int qn = 0; qn < n; ++qn) {
                        const IcV d = icAdd(way[k], way[k - 1], -1);
                        IcPiece pc; pc.a = icW(icAdd(way[k - 1], d, (float)qn / n)); pc.b = icW(icAdd(way[k - 1], d, (float)(qn + 1) / n));
                        pc.road = 2; pc.ha = hB * (at[k - 1] + L * qn / n) / at.back(); pc.hb = hB * (at[k - 1] + L * (qn + 1) / n) / at.back(); ramps.push_back(pc); }
                }
            }
            Log("interchange outer %d %d: straight ramp, nodes %.0f m from the corner on both roads (loop reaches %.0f m)", i, j, qo, loopOut);
            g_icReach = std::max(g_icReach, qo + D);
            cutMAt(A2, sm); cutSAt(sd, B2);
            rampFlow(nBefore, { -e1.x, -e1.z }, e2); ++nRamps;
        }
        mainExt = std::max(g_icReach + 60, Lr + 30 + D);   // (+30: a ramp met its road just before the route's join to the line end - refused)
        for (int sd : sides) {
            float ext = std::max(g_icReach + 40, Bh + Lr) + 20;
            size_t n0 = g_icPieces.size();
            IcLine(Cs(sd), s, g_icType == IC_PARCLO ? -(Bh + Lr + 40) : -ext, g_icType == IC_PARCLO_B ? Bh + Lr + 40 : ext, cutS[sd], hS, Bh, 1, g_icPieces, { -(Bh + Lr), Bh + Lr });
            if (sd) setFlow(n0, sd < 0 ? s : IcV{ -s.x, -s.z });
        }
    } else if (g_icType == IC_DIAMOND || g_icType == IC_HALFDIAMOND) {
        // compressed (user 2026-12-10, photos of real diamonds: the ramps climb to the crossing road): each ramp ends on the
        // second road's embankment, not past its foot - as the cloverleaf loops do (built on embankments since 2026-12-01)
        float Dm = 100 * st + D, Ds = Bh + 25 + 20 * st;   // compact (user 2026-12-02: "too huge, stretched over the whole field")   // the ramp keeps clear of the second road's embankment
        float DmMax = Dm;
        for (int i = -1; i <= 1; i += 2) for (int j = -1; j <= 1; j += 2) {
            if (g_icType == IC_HALFDIAMOND && j < 0) continue;
            IcV e1{ m.x * i, m.z * i }; const int sd = sideOf(e1), sm = sideM({ s.x * j, s.z * j });
            const float Dmi = g_icDmOv[i > 0] > 0 ? g_icDmOv[i > 0] : Dm; DmMax = std::max(DmMax, Dmi);
            IcV A = onM(icAdd(C, m, i * Dmi), sm), B = icAdd(Cs(sd), s, j * Ds);
            cutMAt(A, sm); cutSAt(sd, B);
            // directions along the roads (toward the centre on the main one, outward on the second): the 50 deg turn
            // then sets which side the ramp leaves and meets them (a chord direction crossed the second road)
            { size_t r0 = ramps.size(); IcRamp({ { A, { -m.x * i, -m.z * i } }, { B, { s.x * j, s.z * j } } }, 0, hS(Ds), ramps, false, true, std::max(30.0f, 50 * st)); rampFlow(r0, { -m.x * i, -m.z * i }, { s.x * j, s.z * j }); } ++nRamps;
        }
        mainExt = DmMax + 30;
        for (int sd : sides) { size_t n0 = g_icPieces.size(); IcLine(Cs(sd), s, -(std::max(Ds, Bh + Lr) + 30), std::max(Ds, Bh + Lr) + 30, cutS[sd], hS, Bh, 1, g_icPieces, { -(Bh + Lr), Bh + Lr }); if (sd) setFlow(n0, sd < 0 ? s : IcV{ -s.x, -s.z }); }
    } else if (g_icType == IC_T) {
        // (the small size, 36 m arms, left the ramp's 35 m start stub and its end stub crossing each other: it ran round
        // in a loop - refused, 2026-12-04; the arms are 40 + 35 st m at least and the end stub 25 m)
        const float arm = std::max(80 * st, 40 + 35 * st);
        float Dm = arm + D, Ds = arm;   // 55 m: the ramps' arcs touched the corner of the T - refused
        for (int i = -1; i <= 1; i += 2) {
            IcV e1{ m.x * i, m.z * i }; const int sd = sideOf(e1);
            IcV A = icAdd(C, m, i * Dm), B = icAdd(Cs(sd), s, Ds);
            cutMAt(A); cutSAt(sd, B);
            IcRamp({ { A, { -m.x * i, -m.z * i } }, { B, s } }, 0, 0, ramps, false, true, std::max(30.0f, 40 * st), 25); ++nRamps;
        }
        for (int sd : sides) { cutMAt(Cs(sd)); }
        mainExt = Dm + 60;
        for (int sd : sides) IcLine(Cs(sd), s, 0, Ds + 80, cutS[sd], zero, 0, 1, g_icPieces);      // from the main road outward (a T where it starts)
    } else if (g_icType == IC_TRUMPET) {
        // Trumpet: the second road ends at the main one. One line goes over the main road on a bridge and turns back
        // in a half loop to join it on the far side (the left turn); the other turn is a curved ramp on the near side.
        // A pair of lines: the flyover line is side +1, the other (side -1) ends near the main road and becomes the ramp.
        const float Rl = std::max(40.0f, r * st);
        const int iR = 1, iL = -1;                                        // near ramp toward +m, the loop toward -m
        const int sdF = dual ? sideOf({ m.x * iL, m.z * iL }) : 0, sdR = dual ? -sdF : 0;
        const IcV CF = Cs(sdF), CR = Cs(sdR);
        const float qF = -(Bh + Lr + 20), qR = Bh + Lr + 40;              // the flyover's far end, the near ramp's node
        IcV F = icAdd(CF, s, qF);
        // the half loop beyond the main road: from F heading away, round, back toward the main road on the iL side
        IcV P1 = icAdd(icAdd(F, s, -Rl), m, iL * Rl), P2 = icAdd(F, m, iL * 2 * Rl);
        IcV AL = icAdd(C, m, icDot({ P2.x - C.x, P2.z - C.z }, m) - iL * 30);
        cutMAt(AL);
        {   // the half loop along its circle every 90 deg: the biarc between two circle points with their tangents is the
            // circle itself (three loose points left a corner at its bottom; 45 deg steps gave 15 m arc pieces - refused)
            std::vector<IcWay> w{ { F, { -s.x, -s.z } } };
            IcV O = icAdd(F, m, iL * Rl), u{ -m.x * iL, -m.z * iL }, v{ -s.x, -s.z };
            for (int k = 1; k <= 2; ++k) { float ph = kPi * k / 2;
                IcV P{ O.x + (u.x * cosf(ph) + v.x * sinf(ph)) * Rl, O.z + (u.z * cosf(ph) + v.z * sinf(ph)) * Rl };
                IcV tg{ -u.x * sinf(ph) + v.x * cosf(ph), -u.z * sinf(ph) + v.z * cosf(ph) };
                w.push_back({ P, tg }); }
            w.push_back({ AL, { -m.x * iL, -m.z * iL } });
            IcRamp(w, 0, 0, ramps, false, false, Rl); ++nRamps; (void)P1; }
        // the near ramp: from the second road (its node, or the end of the other line) to the main road on the iR side
        IcV B = icAdd(CR, s, qR), A = icAdd(C, m, iR * (Rl + 60 + D));
        cutMAt(A); if (!dual) cutSAt(sdR, B);
        IcRamp({ { A, { -m.x * iR, -m.z * iR } }, { B, s } }, 0, 0, ramps, false, true, std::max(30.0f, 50 * st)); ++nRamps;
        mainExt = std::max(icLen({ AL.x - C.x, AL.z - C.z }), icLen({ A.x - C.x, A.z - C.z })) + 60;
        const float farQ = qR + 160;
        IcLine(CF, s, qF, farQ, cutS[sdF], hS, Bh, 1, g_icPieces, { -(Bh + Lr), Bh + Lr });
        if (dual) IcLine(CR, s, qR, farQ, cutS[sdR], zero, 0, 1, g_icPieces);
    } else if (g_icType == IC_STAR5 || g_icType == IC_STAR6 || g_icType == IC_STAR3 || g_icType == IC_STAR4) {
        // 5 / 6 sides (user 2026-12-02: "not only 4 entries - 5 and 6 sides too"): a ring at grade, the main road over it
        // on a bridge, the other roads joining the ring; four ramps from the main road (beyond its embankments) to the
        // ring beside it
        const float R = std::max(40.0f, 50 * st + 10), BhR = R + 30, rampA = 40;   // (25 deg: the ramps ran beside the main road's embankment - both embankment pieces refused)
        auto hR = [&](float q) { float d = fabsf(q); return d <= BhR ? H : d < BhR + Lr ? H * (1 - (d - BhR) / Lr) : 0.0f; };
        const std::vector<float> legs = g_icType == IC_STAR5 ? std::vector<float>{ 90, -120, -60 } : g_icType == IC_STAR3 ? std::vector<float>{ std::max(60.0f, g_icAngle) } : g_icType == IC_STAR4 ? std::vector<float>{ std::max(60.0f, g_icAngle), std::max(60.0f, g_icAngle) - 180 } : std::vector<float>{ 60, 120, -120, -60 };
        std::vector<float> nodes;                                         // ring joints, degrees from the main road
        for (float a : legs) nodes.push_back(fmodf(a + 360, 360));
        for (float a : { rampA, -rampA, 180 - rampA, 180 + rampA }) nodes.push_back(fmodf(a + 360, 360));
        std::sort(nodes.begin(), nodes.end());
        const float maxStep = std::max(15.0f, 2 * asinf(std::min(1.0f, 9.0f / R)) * 180 / kPi);   // ring pieces 16 m at least
        std::vector<float> ang;
        for (size_t k = 0; k < nodes.size(); ++k) { float a = nodes[k], b = k + 1 < nodes.size() ? nodes[k + 1] : nodes[0] + 360;
            ang.push_back(a); int n = (int)ceilf((b - a) / maxStep); for (int q = 1; q < n; ++q) ang.push_back(a + (b - a) * q / n); }
        auto ringP = [&](float aDeg) { float al = a0 + aDeg * kPi / 180; return icAdd(C, { cosf(al), sinf(al) }, R); };
        for (size_t k = 0; k < ang.size(); ++k) { IcPiece p; p.a = icW(ringP(ang[k])); p.b = icW(ringP(ang[(k + 1) % ang.size()])); p.road = 3; g_icPieces.push_back(p); }
        for (float a : legs) { float al = a0 + a * kPi / 180; IcPiece p; p.a = icW(icAdd(C, { cosf(al), sinf(al) }, R + 100)); p.b = icW(ringP(a)); p.road = 0; g_icPieces.push_back(p); }
        const float qP = BhR + Lr + 30;
        std::vector<float> cut;
        for (int i = -1; i <= 1; i += 2) {
            IcV P = icAdd(C, m, i * qP); cut.push_back(i * qP);
            for (int j = -1; j <= 1; j += 2) {
                const float a = (i > 0 ? 0.0f : 180.0f) + j * rampA, al = a0 + a * kPi / 180;
                IcV Q = ringP(a), tq{ -sinf(al) * j, cosf(al) * j };   // along the ring away from the main road (from the other side it crossed a leg - refused)
                IcRamp({ { P, { -m.x * i, -m.z * i } }, { Q, tq } }, 0, 0, ramps, false, true, 40); ++nRamps;
            }
        }
        IcLine(C, m, -(qP + 60), qP + 60, cut, hR, BhR, 1, g_icPieces, { -(BhR + Lr), BhR + Lr });
    } else if (g_icType == IC_CROSS) {
        // a plain crossing at grade (docs/interchanges.md): the main road cut at the node, each arm of the second road one
        // piece built FROM the node outward (a piece starting in a road's middle makes a T there; ending there - refused)
        const float L = std::min(140.0f, 70 + 50 * st);
        for (int sd : sides) {
            const IcV P = Cs(sd); cutMAt(P);
            for (int j = -1; j <= 1; j += 2) { IcPiece pc; pc.a = icW(P); pc.b = icW(icAdd(P, s, j * L)); pc.road = 2; pc.arm = true; ramps.push_back(pc); }
        }
        mainExt = L + D;
    } else if (g_icType == IC_OVERPASS) {
        for (int sd : sides) { size_t n0 = g_icPieces.size(); IcLine(Cs(sd), s, -(Bh + Lr + 30), Bh + Lr + 30, cutS[sd], hS, Bh, 1, g_icPieces, { -(Bh + Lr), Bh + Lr }); if (sd) setFlow(n0, sd < 0 ? s : IcV{ -s.x, -s.z }); }
        mainExt = Bh + 60 + DM;
    } else if (g_icType == IC_DUMBBELL) {
        // a diamond whose two crossings on the second road are small rings at grade just past its embankments; each ring
        // takes the second road through and the two ramps from the main road on its side
        const float Rr = std::max(32.0f, 35 * st), Dr = Bh + Lr + Rr + 8,   // (R 25: its 13 m pieces refused; the plain ring's R 32 builds)
             Dm = std::max(60.0f, 90 * st) + DM / 2;
        auto ringAt = [&](IcV B, const std::vector<IcV>& dirs) {   // nodes where the given directions leave the centre, chords >= 10 m
            std::vector<float> nd; for (IcV d : dirs) nd.push_back(atan2f(d.z, d.x));
            std::sort(nd.begin(), nd.end());
            const float step = std::max(22.5f * kPi / 180, 2 * asinf(std::min(1.0f, 6.0f / Rr)));
            std::vector<float> ang;
            for (size_t k = 0; k < nd.size(); ++k) { const float a = nd[k], b = k + 1 < nd.size() ? nd[k + 1] : nd[0] + 2 * kPi; ang.push_back(a);
                const int n = std::max(1, (int)floorf((b - a) / step + 0.01f)); for (int q = 1; q < n; ++q) ang.push_back(a + (b - a) * q / n); }
            for (size_t k = 0; k < ang.size(); ++k) { const float a1 = ang[k], a2 = ang[(k + 1) % ang.size()];
                IcPiece p; p.a = icW(icAdd(B, { cosf(a1), sinf(a1) }, Rr)); p.b = icW(icAdd(B, { cosf(a2), sinf(a2) }, Rr)); p.road = 3; g_icPieces.push_back(p); }
        };
        for (int j = -1; j <= 1; j += 2) {
            const IcV B = icAdd(C, s, j * Dr), toC{ -s.x * j, -s.z * j };
            std::vector<IcV> dirs{ toC, { -toC.x, -toC.z } };
            for (int i = -1; i <= 1; i += 2) {
                const IcV u = icNorm(icAdd(IcV{ m.x * i, m.z * i }, toC, 0.6f));   // the ramp's node: toward the main road's side
                dirs.push_back(u);
                const IcV Q = icAdd(B, u, Rr), tq = icDot({ -u.z, u.x }, toC) < 0 ? IcV{ -u.z, u.x } : IcV{ u.z, -u.x };   // ring tangent away from the bridge
                const int sm = sideM({ s.x * j, s.z * j });
                const IcV A = onM(icAdd(C, m, i * Dm), sm); cutMAt(A, sm);
                size_t r0 = ramps.size(); IcRamp({ { A, { -m.x * i, -m.z * i } }, { Q, tq } }, 0, 0, ramps, false, true, std::max(30.0f, 40 * st), 25); rampFlow(r0, { -m.x * i, -m.z * i }, { s.x * j, s.z * j }); ++nRamps;
            }
            ringAt(B, dirs);
            { IcPiece p; p.a = icW(icAdd(C, s, j * (Dr + Rr))); p.b = icW(icAdd(C, s, j * (Dr + Rr + 80))); p.road = 2; p.arm = true; ramps.push_back(p); }   // the second road on beyond the ring, FROM its node (ending on a ring node: refused)
        }
        IcLine(C, s, -(Dr - Rr), Dr - Rr, cutS[0], hS, Bh, 1, g_icPieces, { -(Bh + Lr), Bh + Lr });
        mainExt = Dm + 50;
    } else if (g_icType == IC_RING3) {
        // Three-level roundabout (docs/interchanges.md; a 20 m bridge over a road is taken, 2026-12-10): the main road at
        // grade, the ring on a 10 m embankment passing over it on two bridges, the second road at 20 m over the ring and
        // the main road on one viaduct. Four ramps climb from the main road to the ring; four level ramps join the ring to
        // the second road where its embankment is 10 m high.
        const float H1 = H, H2 = 2 * H, R = std::max(90.0f, 75 + 30 * st), rampA = 40;   // (40 / 40 at R 78: a 13 m ring piece between two ramp nodes - refused)
        const float Lr2 = H2 / kIcSizeGrade[g_icSize], BhS = R + 35;
        const float al = asinf(std::min(0.9f, 45.0f / R)) * 180 / kPi;     // the ring's chord over the main road: a 60 m bridge with 15 m straight approaches in line with it (a bridge with 36 deg kinks at its ends over the built road was refused, 2026-12-11; the cloverleaf's straight one is taken)
        const float thD = std::clamp(g_icAngle, 80.0f, 90.0f);              // the second road crosses the ring there (at 70 deg its ramp nodes came 5 deg from the main road's)
        const float rampB = std::min(35.0f, thD - rampA - 8);              // ramp nodes 8 deg apart at least (5 deg: a 9 m ring piece - refused at 80 deg)
        auto ringP = [&](float aDeg) { const float a = a0 + aDeg * kPi / 180; return icAdd(C, { cosf(a), sinf(a) }, R); };
        auto ringT = [&](float aDeg, float sg) { const float a = a0 + aDeg * kPi / 180; return IcV{ -sinf(a) * sg, cosf(a) * sg }; };
        std::vector<float> nd{ -al, al, 180 - al, 180 + al, rampA, -rampA, 180 - rampA, 180 + rampA,
            thD - rampB, thD + rampB, 180 + thD - rampB, 180 + thD + rampB };
        for (auto& a : nd) a = fmodf(a + 720, 360);
        std::sort(nd.begin(), nd.end());
        std::vector<IcPiece> bridges;   // (the ring went up before the main road under it: two main road pieces refused)
        for (size_t k = 0; k < nd.size(); ++k) {
            const float a = nd[k], b = k + 1 < nd.size() ? nd[k + 1] : nd[0] + 360;
            const bool over = fabsf(remainderf((a + b) / 2, 180)) < 1;      // the chord over the main road
            const int n = over ? 1 : std::max(1, (int)ceilf((b - a) / 24.0f - 0.01f));
            if (over) {   // approach, bridge, approach on one straight line
                const IcV N1 = ringP(a), N2 = ringP(b), dN = icAdd(N2, N1, -1); const float Lc = icLen(dN), f = 15 / std::max(1.0f, Lc);
                const IcV B1 = icAdd(N1, dN, f), B2 = icAdd(N1, dN, 1 - f);
                IcPiece p; p.road = 3; p.ha = p.hb = H1;
                p.a = icW(N1); p.b = icW(B1); ring3.push_back(p);
                p.a = icW(B2); p.b = icW(N2); ring3.push_back(p);
                p.a = icW(B1); p.b = icW(B2); p.bridge = true;
                if (icDot(dN, nM) > 0) std::swap(p.a, p.b);   // both bridges built the same way across the main road (the mirrored one, built the other way, was refused 2 of 2)
                bridges.push_back(p);
                continue;
            }
            for (int q = 0; q < n; ++q) {
                IcPiece p; p.a = icW(ringP(a + (b - a) * q / n)); p.b = icW(ringP(a + (b - a) * (q + 1) / n)); p.road = 3; p.ha = p.hb = H1;
                ring3.push_back(p);
            }
        }
        // the chain starts right after the east bridge: its last approach was built TO the chain's first end - the game
        // bent it into that piece's continuation and the bridge met a kink (refused, the mirrored west one stood)
        if (!ring3.empty()) std::rotate(ring3.begin(), ring3.end() - 1, ring3.end());
        ring3.insert(ring3.end(), bridges.begin(), bridges.end());   // bridges after the embankments that lead to them
        // the second road: 20 m over the ring and the main road, down to grade over Lr2; nodes where it is 10 m high
        const float qN = BhS + Lr2 / 2;
        auto h2 = [&](float q) { const float d = fabsf(q); return d <= BhS ? H2 : d < BhS + Lr2 ? H2 * (1 - (d - BhS) / Lr2) : 0.0f; };
        IcLine(C, s, -(BhS + Lr2 + 40), BhS + Lr2 + 40, { -qN, qN, -0.5f * R, 0.5f * R }, h2, BhS, 1, g_icPieces, { -(BhS + Lr2), BhS + Lr2 });
        // main road -> ring (climbing to 10 m), along the ring away from the main road
        const float qP = R + 110; std::vector<float> cut;
        for (int i = -1; i <= 1; i += 2) {
            const IcV P = icAdd(C, m, i * qP); cut.push_back(i * qP);
            for (int j = -1; j <= 1; j += 2) {
                const float a = (i > 0 ? 0.0f : 180.0f) + j * rampA;
                IcRamp({ { P, { -m.x * i, -m.z * i } }, { ringP(a), ringT(a, (float)j) } }, 0, H1, ramps, false, true, 40); ++nRamps;
            }
        }
        // ring -> second road, level at 10 m (built from the ring; the end on the raised road toward its node)
        for (int jj = -1; jj <= 1; jj += 2) {
            const float base = jj > 0 ? thD : 180 + thD; const IcV Bn = icAdd(C, s, jj * qN);
            for (int k = -1; k <= 1; k += 2) {
                const float a = base + k * rampB;
                IcRamp({ { ringP(a), ringT(a, (float)k) }, { Bn, { s.x * jj, s.z * jj } } }, H1, H1, ramps, false, true, 40); ++nRamps;
            }
        }
        // the main road's joints kept 25 m inside the ring's bridges (its pieces were cut 9 m from them: the bridges over it
        // or the road under them were refused, 2026-12-11)
        const float xb = R * cosf(al * kPi / 180) - 25;
        cut.push_back(-xb); cut.push_back(xb);
        for (auto& p : cut) cutMs[0].push_back(p);
        mainExt = qP + 60;
    } else {                                    // roundabouts at grade: a ring with nodes where the arms meet it
        float R = std::max(32.0f, r * st);
        std::vector<float> arms;     // degrees from the main road; 0 / 180 are the main road
        if (g_icType == IC_ROUND3) arms = { 0, 180, std::max(45.0f, g_icAngle) };
        else if (g_icType == IC_ROUND5) arms = { 0, 72, 144, 216, 288 };
        else if (g_icType == IC_ROUND6) arms = { 0, 60, 120, 180, 240, 300 };
        else arms = { 0, g_icAngle, 180, 180 + g_icAngle };
        std::vector<float> nd = arms; std::sort(nd.begin(), nd.end());
        // (the old 16-sided ring: 22.5 deg pieces, 12.5 m at R 32 - built 20/20. In game 2026-12-10: pieces of 8-11 m were
        // refused; with 30 deg pieces all six arms of the 6-road ring were refused, with 20-24 deg they build. So pieces
        // of 24 deg at most, and the ring wide enough for 12.5 m pieces.)
        std::vector<float> ang; float dMin = 360;
        for (size_t k = 0; k < nd.size(); ++k) { const float a = nd[k], b = k + 1 < nd.size() ? nd[k + 1] : nd[0] + 360; ang.push_back(a);
            const int n = std::max(1, (int)ceilf((b - a) / 24.0f - 0.01f)); dMin = std::min(dMin, (b - a) / n); for (int q = 1; q < n; ++q) ang.push_back(a + (b - a) * q / n); }
        R = std::max(R, 6.25f / sinf(dMin * kPi / 360));
        auto ringP = [&](float aDeg) { const float al = a0 + aDeg * kPi / 180; return icAdd(C, { cosf(al), sinf(al) }, R); };
        for (size_t k = 0; k < ang.size(); ++k) { IcPiece p; p.a = icW(ringP(ang[k])); p.b = icW(ringP(ang[(k + 1) % ang.size()])); p.road = 3; g_icPieces.push_back(p); }
        for (float a : arms) { const float al = a0 + a * kPi / 180;   // arm: a T off the ring's node
            IcPiece p; p.a = icW(ringP(a)); p.b = icW(icAdd(C, { cosf(al), sinf(al) }, R + 80)); p.road = 2; p.arm = true; g_icPieces.push_back(p); }   // (from the ring's node outward: arms ending on it were refused - 5 of 6 at 6 roads, 2026-12-10)
        nRamps = 0;
    }
    if (!IcRingKind(g_icType) && !g_icExisting) for (int sm : mdual ? std::vector<int>{ -1, 1 } : std::vector<int>{ 0 })
        { size_t n0 = g_icPieces.size(); IcLine(onM(C, sm), m, -mainExt, mainExt, cutMs[sm], zero, 0, 0, g_icPieces); if (sm) setFlow(n0, sm < 0 ? m : IcV{ -m.x, -m.z }); }
    g_icPieces.insert(g_icPieces.end(), ring3.begin(), ring3.end());   // (after the main road it passes over)
    g_icPieces.insert(g_icPieces.end(), ramps.begin(), ramps.end());
    // A built main road is seldom straight (user 2026-12-04: the plan stood straight beside a built curved pair): the
    // design is laid out along the straight m through C, then each ramp end on a main line is moved onto the built line
    // at the same arc length (its normal offset kept) - see below. Not when the user turned or moved the design off it.
    if (g_icExisting && g_icAxis.size() >= 2 && !IcRingKind(g_icType)) {
        size_t i0 = 0; for (size_t k = 0; k < g_icAxisS.size(); ++k) if (fabsf(g_icAxisS[k]) < fabsf(g_icAxisS[i0])) i0 = k;
        const IcV A0 = g_icAxis[i0];
        const IcV t0 = icNorm(i0 + 1 < g_icAxis.size() ? icAdd(g_icAxis[i0 + 1], g_icAxis[i0], -1) : icAdd(g_icAxis[i0], g_icAxis[i0 - 1], -1));
        if (icLen(icAdd(A0, C, -1)) < 5 && fabsf(icDot(t0, m)) > 0.995f) {
            const float sgn = icDot(t0, m) > 0 ? 1.0f : -1.0f;   // the axis runs along m or against it
            auto axisAt = [&](float u, IcV& P, IcV& n) {
                u *= sgn; size_t k = 0; while (k + 2 < g_icAxisS.size() && g_icAxisS[k + 1] < u) ++k;
                const IcV a = g_icAxis[k], b = g_icAxis[k + 1]; const float L = std::max(0.01f, g_icAxisS[k + 1] - g_icAxisS[k]);
                const IcV t = icNorm(icAdd(b, a, -1)); P = icAdd(a, t, u - g_icAxisS[k]);   // (beyond the ends: straight on)
                const IcV ts{ t.x * sgn, t.z * sgn }; n = { -ts.z, ts.x }; (void)L; };
            // Only the ramps are moved: their ends on a main line go onto the built line at the same arc length, and the
            // rest of each ramp follows, less and less over 90 m from that end (bending the whole design along the curve
            // squeezed everything inside the bend into a point; easing it out bent a diamond ramp into a zigzag).
            // A design without a dual main (T, trumpet) on a built pair: it is moved out onto the line on the second road's
            // side, and each end of the second road gets a short link across to the far line (a T at the axis
            // between the two built lines - 14 of 17 pieces refused, 2026-12-04)
            const bool pairBuilt = g_icMainD > 0 && !mdual;
            float vs = 0; for (auto& p : g_icPieces) if (p.road == 1) vs += icDot({ p.a.x + p.b.x - 2 * C.x, p.a.z + p.b.z - 2 * C.z }, nM);
            const float side = vs >= 0 ? 1.0f : -1.0f;
            // (the whole design moved out onto the near line first: the T's widening ramps run a few metres beside the
            // main road's axis - right on the built near line, they folded back on themselves)
            const float off0 = pairBuilt ? side * g_icMainD / 2 : 0;
            if (pairBuilt) for (auto& p : g_icPieces) for (V3* w : { &p.a, &p.b }) { w->x += nM.x * off0; w->z += nM.z * off0; }
            struct Anchor { IcV p, d; int road; IcV farP; float u, v; }; std::vector<Anchor> an;
            auto onMain = [&](float v) { return mdual ? fabsf(fabsf(v) - DM / 2) < 1.5f : fabsf(v - off0) < 1.5f; };
            for (auto& p : g_icPieces) if (p.road == 2 || (p.road == 1 && !mdual)) for (int e = 0; e < 2; ++e) { const V3* w = e ? &p.b : &p.a;
                const IcV P{ w->x, w->z }, d = icAdd(P, C, -1); const float u = icDot(d, m), v = icDot(d, nM);
                if (!onMain(v)) continue;
                p.mainEnd |= e ? 2 : 1;
                const float v2 = v;
                IcV A, n; axisAt(u, A, n);
                an.push_back({ P, icAdd(icAdd(A, n, v2), P, -1), p.road, icAdd(A, n, -v2), u, v2 });
            }
            float worst = 0;
            auto warp = [&](V3& w, int road) {
                const IcV P{ w.x, w.z }; float bd = 1e9f; IcV dl{ 0, 0 };
                // shifted with the anchor less and less over 90 m (turning the start stub with the road too, or the whole
                // ramp, made it worse: 4..6 of 34 pieces refused against 0)
                for (auto& a : an) { if (a.road != road) continue; float d = icLen(icAdd(P, a.p, -1)); if (d < bd) { bd = d; dl = a.d; } }
                float f = std::clamp(1 - bd / 90, 0.0f, 1.0f); f = f * f * (3 - 2 * f);
                const IcV R = icAdd(P, dl, f); worst = std::max(worst, icLen(icAdd(R, P, -1)));
                w.x = R.x; w.z = R.z; w.y = eng::TerrainHeight(w.x, w.z); };
            for (auto& p : g_icPieces) {
                if (p.road != 2 && !(p.road == 1 && !mdual)) continue;
                const IcV ab0{ p.b.x - p.a.x, p.b.z - p.a.z };
                warp(p.a, p.road); warp(p.b, p.road);
                if (p.flow.x != 0 || p.flow.z != 0) { const float k = icDot(p.flow, ab0) >= 0 ? 1.0f : -1.0f; p.flow = { (p.b.x - p.a.x) * k, (p.b.z - p.a.z) * k }; }
            }
            // A ramp joins a built road in the middle of a piece: the game wants ~60 deg there, and on a bend the shifted
            // start stub met the road at ~40 (refused - user's screenshots 2026-12-05). The start slides along the built
            // line toward its stub until the stub meets the road at 65 deg; the stub's far end stays.
            int slid = 0;
            for (auto& a : an) if (a.road == 2) {
                const IcV Q = icAdd(a.p, a.d);
                for (auto& p : g_icPieces) if (p.road == 2) for (int e = 0; e < 2; ++e) {
                    V3& w = e ? p.b : p.a; const V3& o = e ? p.a : p.b;
                    if (fabsf(w.x - Q.x) + fabsf(w.z - Q.z) > 0.5f) continue;
                    IcV A0, n0; axisAt(a.u, A0, n0); const IcV ts{ n0.z, -n0.x };
                    const IcV r{ o.x - Q.x, o.z - Q.z }; const float h = icDot(r, n0) - 0.0f, al = icDot(r, ts);
                    if (fabsf(h) < 3 || atan2f(fabsf(h), fabsf(al)) >= 62 * kPi / 180) continue;
                    const float want = fabsf(h) / tanf(65 * kPi / 180), du = (al >= 0 ? 1.0f : -1.0f) * (fabsf(al) - want);
                    IcV A1, n1; axisAt(a.u + du * icDot(ts, m) / std::max(0.01f, fabsf(icDot(ts, m))), A1, n1);
                    const IcV Q2 = icAdd(A1, n1, a.v);
                    for (auto& p2 : g_icPieces) for (V3* w2 : { &p2.a, &p2.b }) if (fabsf(w2->x - Q.x) + fabsf(w2->z - Q.z) < 0.5f) { w2->x = Q2.x; w2->z = Q2.z; w2->y = eng::TerrainHeight(Q2.x, Q2.z); }
                    ++slid; goto nextAnchor;
                }
                nextAnchor:;
            }
            if (slid) { static int nl2 = 0; if (nl2++ < 20) Log("interchange: %d ramp starts slid along the built road to meet it at 65 deg", slid); }
            if (pairBuilt) for (auto& a : an) if (a.road == 1) { IcPiece lk; lk.a = icW(icAdd(a.p, a.d)); lk.b = icW(a.farP); lk.road = 2; lk.mainEnd = 3; g_icPieces.push_back(lk); }   // (road 2: built after the second road leading into it - built first, the line into its node was refused)
            static int nl = 0; if (nl++ < 20) Log("interchange: ramps fitted to the built road (axis %d points, %.0f m): %d ramp ends on it, moved up to %.1f m", (int)g_icAxis.size(), g_icAxisS.back() - g_icAxisS.front(), (int)an.size(), worst);
        }
    }
    int nBridge = 0; for (auto& p : g_icPieces) nBridge += p.bridge;
    // the footprint (user 2026-12-10: "more compact"): ramps, rings, embankments and bridges along / across the main road
    float u0 = 1e9f, u1 = -1e9f, v0 = 1e9f, v1 = -1e9f;
    for (auto& p : g_icPieces) if (!p.arm && (p.road >= 2 || p.bridge || p.ha > 0.5f || p.hb > 0.5f)) for (const V3* w : { &p.a, &p.b }) {
        const IcV d{ w->x - C.x, w->z - C.z }; const float u = icDot(d, m), v = icDot(d, nM);
        u0 = std::min(u0, u); u1 = std::max(u1, u); v0 = std::min(v0, v); v1 = std::max(v1, v); }
    if (u0 > u1) u0 = u1 = v0 = v1 = 0;
    char b[240]; snprintf(b, sizeof(b), T("%s: %d кусков, съездов %d, мостов %d, занимает %.0f × %.0f м"), T(kIcName[g_icType]), (int)g_icPieces.size(), nRamps, nBridge, u1 - u0, v1 - v0);
    g_icNote = b;
    Log("interchange %d at %.0f %.0f dir %.0f angle %.0f stretch %.2f radius %.0f dual %.0f: %d pieces, %d ramps, %d bridge pieces, footprint %.0f x %.0f m",
        g_icType, C.x, C.z, g_icDir, g_icAngle, g_icStretch, g_icRadius, D, (int)g_icPieces.size(), nRamps, nBridge, u1 - u0, v1 - v0);
}

static void IcApplyEdits() {
    std::vector<IcV> base; std::vector<int> id(g_icPieces.size() * 2);
    size_t side = 0;                             // joints off the main road first: their numbers stay with or without it
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t i = 0; i < g_icPieces.size(); ++i) {
            if ((g_icPieces[i].road == 0) != (pass == 1)) continue;
            for (int e = 0; e < 2; ++e) {
                const V3& w = e ? g_icPieces[i].b : g_icPieces[i].a;
                size_t k = 0; while (k < base.size() && hypotf(base[k].x - w.x, base[k].z - w.z) > 0.5f) ++k;
                if (k == base.size()) base.push_back({ w.x, w.z });
                id[i * 2 + e] = (int)k;
            }
        }
        if (pass == 0) side = base.size();
    }
    char key[96]; snprintf(key, sizeof(key), "%d %d %.2f %.0f %.0f %d", (int)g_icRail, g_icRail ? g_icRType : g_icType, g_icStretch, g_icRadius, g_icRRadius, (int)side);
    if (g_icEditKey != key) { g_icEdit.clear(); g_icEditKey = key; }
    g_icNodesBase = base; g_icNodes = base;
    if (g_icEdit.empty()) return;
    const float a = g_icDir * kPi / 180; const IcV m{ cosf(a), sinf(a) }, n{ -m.z, m.x };
    for (auto& e : g_icEdit) if (e.first < (int)base.size()) g_icNodes[e.first] = icAdd(icAdd(base[e.first], m, e.second.x), n, e.second.z);
    for (size_t i = 0; i < g_icPieces.size(); ++i) {
        IcPiece& p = g_icPieces[i];
        if (!g_icEdit.count(id[i * 2]) && !g_icEdit.count(id[i * 2 + 1])) continue;
        const IcV ab0{ p.b.x - p.a.x, p.b.z - p.a.z };
        p.a = icW(g_icNodes[id[i * 2]]); p.b = icW(g_icNodes[id[i * 2 + 1]]);
        if (p.flow.x != 0 || p.flow.z != 0) { const float k = icDot(p.flow, ab0) >= 0 ? 1.0f : -1.0f; p.flow = { (p.b.x - p.a.x) * k, (p.b.z - p.a.z) * k }; }
    }
}
static const float kIcFill = 10, kIcCut = 12;     // the deepest bank / cutting under an interchange (user 2026-12-13)
// neighbouring heights of the grid differ by lim at most (diagonals by lim * 1.41); pinned cells stay, and no cell goes
// further from its ground h than the bank / cutting allows (that wins over the slope)
static void IcSmooth(std::vector<float>& y, const std::vector<char>& pin, const std::vector<float>& h, int nx, int nz, float lim, float fill = kIcFill, float cut = kIcCut) {
    static const int kN[4][2] = { { 1, 0 }, { 0, 1 }, { 1, 1 }, { -1, 1 } };
    for (int it = 0; it < 600; ++it) {
        float worst = 0;
        for (int q = 0; q < nx * nz; ++q) {
            const int c = it & 1 ? nx * nz - 1 - q : q, i = c % nx, k = c / nx;
            for (auto& d : kN) {
                const int a = i + d[0], b = k + d[1]; if (a < 0 || a >= nx || b >= nz) continue;
                const int o = b * nx + a; const float e = fabsf(y[o] - y[c]) - lim * (d[0] && d[1] ? 1.414f : 1.0f);
                if (e <= 0.01f || (pin[c] && pin[o])) continue;
                const float s = y[o] > y[c] ? e : -e;
                const float wc = y[c], wo = y[o];
                if (pin[c]) y[o] -= s; else if (pin[o]) y[c] += s; else { y[c] += s / 2; y[o] -= s / 2; }
                if (!pin[c]) y[c] = std::clamp(y[c], h[c] - cut, h[c] + fill);
                if (!pin[o]) y[o] = std::clamp(y[o], h[o] - cut, h[o] + fill);
                worst = std::max({ worst, fabsf(y[c] - wc), fabsf(y[o] - wo) });
            }
        }
        if (worst < 0.05f) break;
    }
}
static void IcGround() {
    if (g_icPieces.empty()) return;
    float x0 = 1e9f, x1 = -1e9f, z0 = 1e9f, z1 = -1e9f;
    for (auto& p : g_icPieces) for (const V3* w : { &p.a, &p.b }) { x0 = std::min(x0, w->x); x1 = std::max(x1, w->x); z0 = std::min(z0, w->z); z1 = std::max(z1, w->z); }
    x0 -= 40; z0 -= 40; x1 += 40; z1 += 40;
    IcSurface S; S.step = std::max(10.0f, sqrtf((x1 - x0) * (z1 - z0) / 30000)); S.ox = x0; S.oz = z0;
    S.nx = (int)ceilf((x1 - x0) / S.step) + 1; S.nz = (int)ceilf((z1 - z0) / S.step) + 1;
    S.y.resize((size_t)S.nx * S.nz); std::vector<char> pin(S.y.size(), 0);
    for (int k = 0; k < S.nz; ++k) for (int i = 0; i < S.nx; ++i) { const float h = eng::TerrainHeight(x0 + i * S.step, z0 + k * S.step); S.y[k * S.nx + i] = h < 0 ? 1.0f : h; }   // (under water: a bank)
    // the ground of the roads and tracks already there stays
    for (int mo : { 0xf7a0, 0xf968, 0xf908 }) {
        std::vector<std::vector<V3>> L; eng::ListNetLines(mo, L);
        for (auto& l : L) for (size_t q = 0; q + 1 < l.size(); ++q) {
            const int n = std::max(1, (int)(hypotf(l[q + 1].x - l[q].x, l[q + 1].z - l[q].z) / 5));
            for (int t = 0; t <= n; ++t) {
                const float x = l[q].x + (l[q + 1].x - l[q].x) * t / n, z = l[q].z + (l[q + 1].z - l[q].z) * t / n;
                if (x < x0 || x > x1 || z < z0 || z > z1) continue;
                for (int i = (int)((x - x0 - 15) / S.step); i <= (int)((x - x0 + 15) / S.step); ++i) for (int k = (int)((z - z0 - 15) / S.step); k <= (int)((z - z0 + 15) / S.step); ++k) {
                    if (i < 0 || k < 0 || i >= S.nx || k >= S.nz || hypotf(x0 + i * S.step - x, z0 + k * S.step - z) > 15) continue;
                    pin[k * S.nx + i] = 1; S.y[k * S.nx + i] = eng::TerrainHeight(x0 + i * S.step, z0 + k * S.step);
                }
            }
        }
    }
    if (g_icGrade < 0.05f) {                    // 0 %: one level platform
        double sum = 0; int n = 0; for (size_t k = 0; k < S.y.size(); ++k) if (!pin[k]) { sum += S.y[k]; ++n; }
        for (size_t k = 0; k < S.y.size(); ++k) if (!pin[k] && n) S.y[k] = std::clamp((float)(sum / n), S.y[k] - kIcCut, S.y[k] + kIcFill);
    } else { const std::vector<float> h = S.y; IcSmooth(S.y, pin, h, S.nx, S.nz, (g_icRail ? std::min(g_icGrade, 1.0f) : g_icGrade) / 100 * S.step);
        // but never steeper than 8 % (rail 3 %), whatever it digs: a bridge at 20 % was refused (2026-12-13)
        IcSmooth(S.y, pin, h, S.nx, S.nz, (g_icRail ? 0.03f : 0.08f) * S.step, 1e9f, 1e9f); }
    g_icSurf = std::move(S);
}
// the design with the user's changes, on its ground
static void IcGenerate() {
    g_icBuilt = false;
    IcShape();
    if (g_icPieces.empty()) return;
    IcApplyEdits();
    IcGround();
    float fill = 0, cut = 0;
    for (auto& p : g_icPieces) if (!p.bridge) for (int q = 0; q <= 4; ++q) {
        const float x = p.a.x + (p.b.x - p.a.x) * q / 4, z = p.a.z + (p.b.z - p.a.z) * q / 4, d = g_icSurf.At(x, z) - eng::TerrainHeight(x, z);
        fill = std::max(fill, d); cut = std::max(cut, -d);
    }
    char b[160]; snprintf(b, sizeof(b), T("Земляные работы: насыпь до %.1f м, выемка до %.1f м"), fill, cut);
    g_icNote += "\n"; g_icNote += b;
}

static void IcJobs(const std::vector<IcPiece>& pieces, V3 centre, std::vector<eng::InstantJob>& jobs);
static void IcBuild() {
    PlanMarkBuilt();
    if (g_icPieces.empty() || eng::InstantBusy()) return;
    std::vector<eng::InstantJob> jobs;
    IcJobs(g_icPieces, g_icC, jobs);
    // inside a ring the ground is made level too: a hump there stood through the bridge's deck (user 2026-12-13)
    float R = 0; for (auto& p : g_icPieces) if (p.road == 3) R = std::max(R, hypotf(p.a.x - g_icC.x, p.a.z - g_icC.z));
    g_bedExtra.clear();
    float ox = 0, oz = 0, step = 0;
    if (R > 0 && !g_icSurf.y.empty() && eng::TerrainGrid(ox, oz, step))
        for (int cx = (int)ceilf((g_icC.x - R - ox) / step); cx <= (int)floorf((g_icC.x + R - ox) / step); ++cx)
            for (int cz = (int)ceilf((g_icC.z - R - oz) / step); cz <= (int)floorf((g_icC.z + R - oz) / step); ++cz) {
                const float x = ox + cx * step, z = oz + cz * step;
                if (hypotf(x - g_icC.x, z - g_icC.z) < R - 6) g_bedExtra.push_back({ x, g_icSurf.At(x, z), z }); }
    BuildWithEmbankments(jobs);
    g_icBuilt = true;
    Log("interchange build: %d pieces queued", (int)jobs.size());
}
static void IcJobs(const std::vector<IcPiece>& pieces, V3 centre, std::vector<eng::InstantJob>& jobs) {
    const bool rail = g_icRail;
    const InfKind& rk = rail ? kInfRails[g_infRailKind] : kInfRoads[g_icKind >= 0 ? g_icKind : g_infKind];
    const InfKind& bk = rail ? InfRailBridge() : kInfBridgeKinds[g_infBridgeKind];
    // through roads first (main, second, ring), then the ramps that start on them
    // the second road toward its bridge, the bridge last: an embankment piece started at the end of a built bridge was
    // refused (both sides, in game 2026-11-30); built toward the bridge and the bridge after it, it stands
    std::vector<IcPiece> order;
    {   V3 c = centre;
        auto dist = [&](const IcPiece& p) { return hypotf((p.a.x + p.b.x) / 2 - c.x, (p.a.z + p.b.z) / 2 - c.z); };
        std::vector<IcPiece> a, b, br, r;
        for (auto p : pieces) {
            if (p.road == 1 && hypotf(p.a.x - c.x, p.a.z - c.z) < hypotf(p.b.x - c.x, p.b.z - c.z)) { std::swap(p.a, p.b); std::swap(p.ha, p.hb); }   // toward the centre
            (p.road == 1 ? (p.bridge ? br : b) : p.road == 2 ? r : a).push_back(p);
        }
        std::stable_sort(b.begin(), b.end(), [&](const IcPiece& x, const IcPiece& y) { return dist(x) > dist(y); });
        order = a; order.insert(order.end(), b.begin(), b.end()); order.insert(order.end(), br.begin(), br.end()); order.insert(order.end(), r.begin(), r.end());
    }
    // a ramp's last straight is built from the road it joins back to the ramp: the game had joined that road's pieces
    // into one there, and a piece ending in the middle of a road is refused - one starting there makes a T (69 deg
    // cloverleaf, 2026-12-04)
    std::vector<V3> raisedNodes;
    for (auto& p : order) {
        if (p.road != 2 || p.curve) continue;
        bool cont = false; for (auto& q : order) if (q.road == 2 && &q != &p && hypotf(q.a.x - p.b.x, q.a.z - p.b.z) < 0.5f) { cont = true; break; }
        bool fed = false; for (auto& q : order) if (q.road == 2 && &q != &p && hypotf(q.b.x - p.a.x, q.b.z - p.a.z) < 0.5f) { fed = true; break; }
        if (!cont && fed) {
            // two ramps ending in one node on a raised road (cloverleaf loops of both sides): the second one built from
            // that node was refused (2 of 55, 2026-12-10) - it is built toward the node instead (ending on a node is taken)
            // (dual roads, 2026-12-11: single loops started from their raised node were refused too, 2 of 62) - so every
            // ramp end on a raised road is built toward its node
            const bool raised = p.hb > 0.5f; (void)raisedNodes;
            if (!raised) { std::swap(p.a, p.b); std::swap(p.ha, p.hb); }
        }
    }
    for (int pass = 0; pass < 2; ++pass) for (auto& p : order) {
        if ((p.road == 2) != (pass == 1)) continue;
        const bool ow = !rail && g_icOneWay && (p.flow.x != 0 || p.flow.z != 0) && (g_icOneWayKind == 0 || p.bridge || InfAsphalt(rk));
        // a built one-lane main road takes no other kind of road in the middle of a piece, a one-lane one it does (in
        // game 2026-12-05): the piece of a ramp / second road touching it is one-lane, the rest joins at its node
        const bool olJoin = !rail && g_icExisting && g_icMainOneLane && p.mainEnd && !p.bridge;
        const InfKind& k = p.bridge ? bk : (ow && g_icOneWayKind == 0) || olJoin ? kInfRoads[7] : rk;
        eng::InstantJob j; j.kind = 1; j.mgr = rail ? 0xf908 : 0; j.type = k.tool; j.lineType = k.type; j.sub = k.sub;
        j.a = p.a; j.b = p.b; j.ha = p.ha; j.hb = p.hb; j.curve = p.curve; j.design = true;
        if (!g_icSurf.y.empty()) { j.ha += g_icSurf.At(p.a.x, p.a.z) - eng::TerrainHeight(p.a.x, p.a.z); j.hb += g_icSurf.At(p.b.x, p.b.z) - eng::TerrainHeight(p.b.x, p.b.z); }
        if (ow || (olJoin && (p.flow.x != 0 || p.flow.z != 0))) j.oneWay = (p.b.x - p.a.x) * p.flow.x + (p.b.z - p.a.z) * p.flow.z > 0 ? 1 : 2;
        jobs.push_back(j);
    }
}

// The route sets its own interchanges (user, 2026-11-30): where a straight stretch of the main line crosses a built
// road, the stretch +-E round the crossing is replaced by a diamond (the route on a bridge over the road, four ramps
// to it). The route must run straight there (checked); the parallel line is not handled.
static void IcAutoForRoute(std::vector<InfPiece>& route, std::vector<InfPiece>* route2, std::vector<eng::InstantJob>& extra) {
    std::vector<std::vector<V3>> L; eng::ListNetLines(0xf7a0, L);
    auto segX = [](V3 a, V3 b, V3 c, V3 d, float& t, float& u) {
        float rx = b.x - a.x, rz = b.z - a.z, sx = d.x - c.x, sz = d.z - c.z, den = rx * sz - rz * sx;
        if (fabsf(den) < 1e-6f) return false;
        t = ((c.x - a.x) * sz - (c.z - a.z) * sx) / den; u = ((c.x - a.x) * rz - (c.z - a.z) * rx) / den;
        return t > 0 && t < 1 && u >= 0 && u <= 1;
    };
    // the window's own settings are kept: the generator works on the globals
    int sType = g_icType; float sAng = g_icAngle, sSt = g_icStretch, sDir = g_icDir; V3 sC = g_icC; bool sEx = g_icExisting, sPl = g_icPlaced, sDual = g_icDual, sMD = g_icMainDual; float sDD = g_icDualD;
    g_icMainDual = false;
    const int sKind = g_icKind, sOwK = g_icOneWayKind; const bool sOw = g_icOneWay; g_icKind = -1; g_icOneWay = g_infOneWay && route2 && !route2->empty(); g_icOneWayKind = g_infOneWayKind;
    // with the parallel line the diamond has a dual second road: the route is its side -1 line, the parallel one (left
    // of the route at the axis distance) its side +1 line
    const bool par = route2 && !route2->empty();
    // the dual second road keeps 22 m between its lines at least (two embankments 10 m apart collided: 12 pieces refused,
    // in game 2026-12-01); a closer parallel line swings out to it and back over 6 m of length per metre of shift
    g_icDual = par; if (par) g_icDualD = std::max(g_infParallelDist, 22.0f);   // (22 m: 56/56 in the auto test; 45 m swing - a swing piece refused)
    const float swing = par ? (g_icDualD - g_infParallelDist) * 6 : 0;
    std::vector<V3> done; int made = 0, skipped = 0;
    for (size_t k = 0; k < route.size(); ++k) {
        const InfPiece pc = route[k]; if (pc.bridge || pc.tunnel || pc.curve) continue;
        bool handled = false;
        for (size_t li = 0; li < L.size() && !handled; ++li) for (size_t q = 0; q + 1 < L[li].size() && !handled; ++q) {
            const auto& l = L[li];
            float t, u; if (!segX(pc.a, pc.b, l[q], l[q + 1], t, u)) continue;
            V3 X{ pc.a.x + (pc.b.x - pc.a.x) * t, 0, pc.a.z + (pc.b.z - pc.a.z) * t };
            bool closeBy = false; for (auto& dpt : done) if (hypotf(dpt.x - X.x, dpt.z - X.z) < 400) closeBy = true;
            if (closeBy) continue;
            float ra = atan2f(l[q + 1].z - l[q].z, l[q + 1].x - l[q].x), da = atan2f(pc.b.z - pc.a.z, pc.b.x - pc.a.x);
            float th = remainderf(da - ra, 2 * kPi);                       // from the road to the route
            if (th < 0) { ra += kPi; th += kPi; }                            // the road taken the other way: 0..180
            if (th > kPi / 2) { ra += kPi; th = th - kPi; }                  // -90..90: the generator's s = m turned by th
            if (fabsf(th) < kPi / 6) { ++skipped; continue; }
            // the route bends where the search met the road: the interchange lies on the straight between the route's
            // points E + 20 m either side of the crossing (along the route), centred where that straight meets the road
            std::vector<float> acc{ 0 };                                     // arc length at the start of each piece
            for (auto& r : route) acc.push_back(acc.back() + hypotf(r.b.x - r.a.x, r.b.z - r.a.z));
            const float sX = acc[k] + hypotf(X.x - pc.a.x, X.z - pc.a.z);
            auto at = [&](float sv) { sv = std::clamp(sv, 0.0f, acc.back()); size_t i = 0; while (i + 1 < route.size() && acc[i + 1] < sv) ++i;
                float L = std::max(0.01f, acc[i + 1] - acc[i]), f = (sv - acc[i]) / L; const InfPiece& r = route[i];
                V3 P{ r.a.x + (r.b.x - r.a.x) * f, 0, r.a.z + (r.b.z - r.a.z) * f }; P.y = eng::TerrainHeight(P.x, P.z); return P; };
            g_icType = IC_DIAMOND; g_icStretch = 1; g_icExisting = true; g_icPlaced = true;
            float Eg = 45 + 143 + 60 + 60 + 20 + swing;                              // the diamond's second road reaches ~E from its centre
            V3 Pm = at(sX - Eg), Pp = at(sX + Eg);
            float dlen = hypotf(Pp.x - Pm.x, Pp.z - Pm.z); handled = true;
            if (dlen < 2 * Eg * 0.8f || sX - Eg < 0 || sX + Eg > acc.back()) { ++skipped; Log("interchange auto: crossing at %.0f %.0f skipped - no room along the route", X.x, X.z); continue; }
            IcV dr{ (Pp.x - Pm.x) / dlen, (Pp.z - Pm.z) / dlen };
            {   // the straight Pm-Pp against the road line
                float rx = l[q + 1].x - l[q].x, rz = l[q + 1].z - l[q].z, den = dr.x * rz - dr.z * rx;
                if (fabsf(den) < 1e-4f) { ++skipped; continue; }
                float tt = ((l[q].x - Pm.x) * rz - (l[q].z - Pm.z) * rx) / den;
                X = { Pm.x + dr.x * tt, 0, Pm.z + dr.z * tt }; X.y = eng::TerrainHeight(X.x, X.z);
                if (fabsf(tt - dlen / 2) > 40) { ++skipped; Log("interchange auto: crossing at %.0f %.0f skipped - the route's straight meets the road off centre", X.x, X.z); continue; }
                da = atan2f(dr.z, dr.x); th = remainderf(da - ra, 2 * kPi);
                if (th < 0) { ra += kPi; th += kPi; }
                if (th > kPi / 2) { ra += kPi; th = th - kPi; }
                if (fabsf(th) < kPi / 6) { ++skipped; continue; }
                if (th < 0) { ra += kPi; th = kPi + th; }
            }
            g_icAngle = th * 180 / kPi; g_icDir = ra * 180 / kPi;
            // which side of the route the parallel line really lies on (a route drawn from its far end has it on the
            // right: the dual line was put on the other side and the swing crossed the route - refused, 2026-12-01)
            float parSide = 1;
            if (par) { float bd = 1e9f; IcV nS0{ -dr.z, dr.x };
                for (auto& r2 : *route2) for (const V3* q : { &r2.a, &r2.b }) { float d = hypotf(q->x - X.x, q->z - X.z); if (d < bd) { bd = d; parSide = icDot({ q->x - X.x, q->z - X.z }, nS0) >= 0 ? 1.0f : -1.0f; } } }
            const float sD = parSide * g_icDualD;
            if (par) Log("interchange auto: route crossing X %.1f %.1f, route dir %.2f %.2f, parallel line on the %s (side %.0f)", X.x, X.z, dr.x, dr.z, parSide > 0 ? "left" : "right", parSide);
            {   // the centre on the main road between the two lines (the route is the side -1 line through X)
                IcV mm{ cosf(ra), sinf(ra) }, nS{ -dr.z, dr.x }; float mn = icDot(mm, nS);
                g_icC = X;
                if (par && fabsf(mn) > 1e-3f) { g_icC.x += mm.x * sD / (2 * mn); g_icC.z += mm.z * sD / (2 * mn); }
                // the ramps start on a node of the road where it has one 120..230 m out (a ramp from the middle of a
                // road piece still in the construction plan was refused - 4 of 43, in game 2026-12-01; a finished
                // road is split there by the game)
                const float D0 = par ? g_icDualD : 0;
                std::vector<eng::NetPiece> NP; std::vector<eng::NetNode> NN; eng::ListNetPieces(0xf7a0, NP, NN);   // (exact node positions)
                for (int side = 0; side < 2; ++side) {
                    float best = -1, bd = 1e9f;
                    for (auto& nd : NN) { const V3* P = &nd.p;
                        float al = (P->x - g_icC.x) * mm.x + (P->z - g_icC.z) * mm.z, off = fabsf(-(P->x - g_icC.x) * mm.z + (P->z - g_icC.z) * mm.x);
                        float d = side ? al : -al;
                        if (off < 3 && d > 120 + D0 && d < 230 + D0 && fabsf(d - 160 - D0) < bd) { bd = fabsf(d - 160 - D0); best = d; }
                    }
                    g_icDmOv[side] = best;
                }
                {   std::string nl; for (auto& nd : NN) { float al = (nd.p.x - g_icC.x) * mm.x + (nd.p.z - g_icC.z) * mm.z, off = fabsf(-(nd.p.x - g_icC.x) * mm.z + (nd.p.z - g_icC.z) * mm.x);
                        if (off < 10 && fabsf(al) < 300) { char q[40]; snprintf(q, sizeof(q), " %.0f(%.1f,deg %d)", al, off, nd.deg); nl += q; } }
                    Log("interchange auto: road nodes along the main road:%s", nl.c_str()); }
                if (g_icDmOv[0] > 0 || g_icDmOv[1] > 0) Log("interchange auto: ramps from road nodes at %.0f / %.0f m", g_icDmOv[0], g_icDmOv[1]);
            }
            IcShape(); g_icDmOv[0] = g_icDmOv[1] = -1;
            float E = 0;
            for (auto& p : g_icPieces) if (p.road == 1) for (V3* e : { &p.a, &p.b }) E = std::max(E, fabsf((e->x - X.x) * dr.x + (e->z - X.z) * dr.z));
            V3 Sm{ X.x - dr.x * E, 0, X.z - dr.z * E }, Sp{ X.x + dr.x * E, 0, X.z + dr.z * E }; Sm.y = eng::TerrainHeight(Sm.x, Sm.z); Sp.y = eng::TerrainHeight(Sp.x, Sp.z);
            // the route keeps what lies before Pm and after Pp (by length along it), joined to the diamond's road ends
            std::vector<InfPiece> nr;
            for (size_t i = 0; i < route.size(); ++i) {
                InfPiece r = route[i]; float s0 = acc[i], s1 = acc[i + 1];
                if (s1 <= sX - Eg || s0 >= sX + Eg) { nr.push_back(r); continue; }
                if (s0 < sX - Eg) { r.b = Pm; r.hb = 0; r.curve = false; if (hypotf(r.b.x - r.a.x, r.b.z - r.a.z) >= 12) nr.push_back(r);
                    InfPiece c1 = r; c1.a = Pm; c1.b = Sm; c1.ha = c1.hb = 0; c1.bridge = c1.tunnel = false; if (hypotf(Sm.x - Pm.x, Sm.z - Pm.z) >= 1) nr.push_back(c1); }
                if (s1 > sX + Eg) { InfPiece c2 = r; c2.a = Sp; c2.b = Pp; c2.ha = c2.hb = 0; c2.curve = false; c2.bridge = c2.tunnel = false; if (hypotf(Pp.x - Sp.x, Pp.z - Sp.z) >= 1) nr.push_back(c2);
                    r.a = Pp; r.ha = 0; r.curve = false; if (hypotf(r.b.x - r.a.x, r.b.z - r.a.z) >= 12) nr.push_back(r); }
            }
            route.swap(nr);
            if (par) {   // the parallel line: cut the same way round its own crossing (side +1 line of the diamond)
                IcV mm{ cosf(ra), sinf(ra) }, nS{ -dr.z, dr.x }; float mn = icDot(mm, nS);
                V3 C2 = g_icC; if (fabsf(mn) > 1e-3f) { C2.x += mm.x * sD / (2 * mn); C2.z += mm.z * sD / (2 * mn); }
                V3 S2m{ C2.x - dr.x * E, 0, C2.z - dr.z * E }, S2p{ C2.x + dr.x * E, 0, C2.z + dr.z * E }; S2m.y = eng::TerrainHeight(S2m.x, S2m.z); S2p.y = eng::TerrainHeight(S2p.x, S2p.z);
                std::vector<InfPiece> n2; int cut2 = 0;
                for (auto r : *route2) {
                    float a1 = (r.a.x - C2.x) * dr.x + (r.a.z - C2.z) * dr.z, b1 = (r.b.x - C2.x) * dr.x + (r.b.z - C2.z) * dr.z;
                    float la = fabsf(-(r.a.x - C2.x) * dr.z + (r.a.z - C2.z) * dr.x), lb = fabsf(-(r.b.x - C2.x) * dr.z + (r.b.z - C2.z) * dr.x);
                    bool near2 = std::min(la, lb) < 60;
                    bool ain = fabsf(a1) < Eg && la < 60, bin = fabsf(b1) < Eg && lb < 60;
                    if (ain && bin) { ++cut2; continue; }
                    if (!ain && !bin) { if (near2 && a1 * b1 < 0 && fabsf(a1) < 2 * Eg && fabsf(b1) < 2 * Eg) { ++cut2; continue; } n2.push_back(r); continue; }
                    float edge = (ain ? b1 : a1) > 0 ? Eg : -Eg, tt = (edge - a1) / (b1 - a1);
                    V3 P{ r.a.x + (r.b.x - r.a.x) * tt, 0, r.a.z + (r.b.z - r.a.z) * tt }; P.y = eng::TerrainHeight(P.x, P.z);
                    InfPiece c = r; c.ha = c.hb = 0; c.curve = c.bridge = c.tunnel = false;
                    if (ain) { r.a = P; r.ha = 0; r.curve = false; c.a = (edge > 0 ? S2p : S2m); c.b = P; }
                    else { r.b = P; r.hb = 0; r.curve = false; c.a = P; c.b = (edge > 0 ? S2p : S2m); }
                    if (ain) { if (hypotf(c.b.x - c.a.x, c.b.z - c.a.z) >= 1) n2.push_back(c); if (hypotf(r.b.x - r.a.x, r.b.z - r.a.z) >= 12) n2.push_back(r); }
                    else { if (hypotf(r.b.x - r.a.x, r.b.z - r.a.z) >= 12) n2.push_back(r); if (hypotf(c.b.x - c.a.x, c.b.z - c.a.z) >= 1) n2.push_back(c); }
                }
                route2->swap(n2);
                Log("interchange auto: parallel line cut round %.0f %.0f (%d pieces dropped)", C2.x, C2.z, cut2);
            }
            IcJobs(g_icPieces, g_icC, extra);
            done.push_back(X); ++made;
            Log("interchange auto: diamond at %.0f %.0f, road at %.0f deg, crossing %.0f deg, route cut over +-%.0f m", X.x, X.z, g_icDir, g_icAngle, E);
            k = (size_t)-1;                                                    // the route changed: from its start again
        }
    }
    g_icType = sType; g_icAngle = sAng; g_icStretch = sSt; g_icDir = sDir; g_icC = sC; g_icExisting = sEx; g_icPlaced = sPl; g_icDual = sDual; g_icDualD = sDD; g_icMainDual = sMD; g_icKind = sKind; g_icOneWay = sOw; g_icOneWayKind = sOwK;
    if (sPl) IcGenerate(); else g_icPieces.clear();
    if (made || skipped) Log("interchange auto: %d diamonds, %d crossings skipped", made, skipped);
}

// pieces from A (the road there runs in direction t, the piece before ends so) to B: an arc of the circle tangent to t, in
// pieces of 60 m at most along it (a 200 m arc piece was refused), each continuing the one before
static void IcArcPieces(V3 A, IcV t, V3 B, const InfPiece& tmpl, std::vector<InfPiece>& out) {
    std::vector<V3> sh; V3 te; PieceShape(A, B, true, { t.x, 0, t.z }, 64, sh, te);
    float len = 0; for (size_t k = 1; k < sh.size(); ++k) len += hypotf(sh[k].x - sh[k - 1].x, sh[k].z - sh[k - 1].z);
    const int n = std::max(1, (int)ceilf(len / 60));
    V3 prev = A;
    for (int q = 1; q <= n; ++q) {
        V3 P = q == n ? B : sh[64 * q / n]; if (q < n) P.y = eng::TerrainHeight(P.x, P.z);
        InfPiece c = tmpl; c.a = prev; c.b = P; c.ha = c.hb = 0; c.curve = true; c.bridge = c.tunnel = false; c.join = 0; c.rev = false;
        out.push_back(c); prev = P;
    }
}
// from P (direction t0) to Q arriving in direction t1: a biarc - two arcs meeting at J, the second ending exactly in t1 -
// when both arcs are Rmin or wider; else one straight piece
static void IcBiarc(V3 P, IcV t0, V3 Q, IcV t1, float Rmin, const InfPiece& tmpl, std::vector<InfPiece>& out) {
    IcV v{ Q.x - P.x, Q.z - P.z }; const float vv = icDot(v, v);
    IcV ts{ t0.x + t1.x, t0.z + t1.z }; const float b = icDot(v, ts), a = 2 * (icDot(t0, t1) - 1);
    const float d = fabsf(a) < 1e-5f ? (b > 1e-4f ? vv / (2 * b) : -1) : (b - sqrtf(std::max(0.0f, b * b - a * vv))) / a;
    auto rad = [](V3 A, IcV t, V3 B) { float cx = B.x - A.x, cz = B.z - A.z, cr = t.x * cz - t.z * cx; return fabsf(cr) < 1e-4f ? 1e9f : fabsf((cx * cx + cz * cz) / (2 * cr)); };
    if (vv > 1 && d > 0.5f && d < sqrtf(vv)) {
        IcV Q0 = icAdd({ P.x, P.z }, t0, d), Q1 = icAdd({ Q.x, Q.z }, t1, -d);
        V3 J{ (Q0.x + Q1.x) / 2, 0, (Q0.z + Q1.z) / 2 }; J.y = eng::TerrainHeight(J.x, J.z);
        IcV tJ = icNorm({ Q1.x - Q0.x, Q1.z - Q0.z });
        if (rad(P, t0, J) >= Rmin && rad(J, tJ, Q) >= Rmin) { IcArcPieces(P, t0, J, tmpl, out); IcArcPieces(J, tJ, Q, tmpl, out); return; }
    }
    InfPiece c = tmpl; c.a = P; c.b = Q; c.ha = c.hb = 0; c.curve = false; c.bridge = c.tunnel = false; c.join = 0; c.rev = false; out.push_back(c);
}
// cut a route line round the interchange line o + dir * [lo, hi]: the run of pieces next to it (the one lying along it
// nearest o, and its neighbours while they stay within its half length + 70 m of o) is dropped; where the route leaves
// and re-enters that circle it is cut on its own curve and joined to the nearer line end by a biarc - tangent to the route
// and to the line (user 2026-12-02: "sharp angles"; the straight joins left kinks). The route need not run straight there.
static bool IcCutRouteLine(std::vector<InfPiece>& L, IcV o, IcV dir, float lo, float hi, V3& Lm, V3& Lp) {
    const float rho = std::max(fabsf(lo), fabsf(hi)) + 120;   // (+70: the joins zigzagged - user 2026-12-04 "the route is crooked")
    auto w = [](IcV p) { V3 v{ p.x, 0, p.z }; v.y = eng::TerrainHeight(v.x, v.z); return v; };
    Lm = w(icAdd(o, dir, lo)); Lp = w(icAdd(o, dir, hi));
    auto dist = [&](const V3& p) { return hypotf(p.x - o.x, p.z - o.z); };
    int seed = -1; float bd = 1e9f;
    for (size_t i = 0; i < L.size(); ++i) {
        const InfPiece& r = L[i]; if (r.join) continue;
        IcV t{ r.b.x - r.a.x, r.b.z - r.a.z }; float l = icLen(t); if (l < 1) continue;
        if (fabsf(icDot(t, dir)) / l < 0.7f) continue;
        float u = std::clamp(((o.x - r.a.x) * t.x + (o.z - r.a.z) * t.z) / (l * l), 0.0f, 1.0f);
        float d = hypotf(r.a.x + t.x * u - o.x, r.a.z + t.z * u - o.z);
        if (d < bd) { bd = d; seed = (int)i; }
    }
    if (seed < 0 || bd > 30) return false;
    int i0 = seed, i1 = seed;
    while (i0 > 0 && dist(L[i0].a) < rho && hypotf(L[i0 - 1].b.x - L[i0].a.x, L[i0 - 1].b.z - L[i0].a.z) < 0.5f) --i0;
    while (i1 + 1 < (int)L.size() && dist(L[i1].b) < rho && hypotf(L[i1 + 1].a.x - L[i1].b.x, L[i1 + 1].a.z - L[i1].b.z) < 0.5f) ++i1;
    if (dist(L[i0].a) < rho || dist(L[i1].b) < rho) return false;   // the route starts / ends inside the interchange
    for (int i = i0; i <= i1; ++i) if (L[i].bridge || L[i].tunnel) return false;
    // each piece's start direction, as the game builds it (an arc continues the piece before)
    std::vector<V3> tStart(L.size());
    {   V3 t{ 0, 0, 0 }, endPrev{ 1e9f, 0, 1e9f };
        for (size_t k = 0; k < L.size(); ++k) {
            const bool cont = hypotf(L[k].a.x - endPrev.x, L[k].a.z - endPrev.z) < 0.5f;
            V3 ch{ L[k].b.x - L[k].a.x, 0, L[k].b.z - L[k].a.z }; float cl = std::max(0.01f, hypotf(ch.x, ch.z));
            tStart[k] = cont && hypotf(t.x, t.z) > 0.5f ? t : V3{ ch.x / cl, 0, ch.z / cl };
            std::vector<V3> sh; V3 te; PieceShape(L[k].a, L[k].b, L[k].curve && !L[k].rev && cont, tStart[k], 4, sh, te); t = te; endPrev = L[k].b;
        }
    }
    // the point where piece k's own curve crosses the circle, and the road's direction there
    auto crossOn = [&](int k, bool fromA, V3& X, IcV& tX) {
        const InfPiece& r = L[k]; std::vector<V3> sh; V3 te;
        PieceShape(r.a, r.b, r.curve && !r.rev, tStart[k], 96, sh, te);
        int at = -1;
        for (int q = 0; q + 1 < (int)sh.size(); ++q) { bool in0 = dist(sh[q]) < rho, in1 = dist(sh[q + 1]) < rho; if (in0 != in1) { at = q; if (fromA) break; } }
        if (at < 0) at = fromA ? 95 : 0;
        X = sh[at + (fromA ? 0 : 1)]; X.y = eng::TerrainHeight(X.x, X.z);
        tX = icNorm({ sh[at + 1].x - sh[at].x, sh[at + 1].z - sh[at].z });
    };
    auto nearer = [&](const V3& p) { return hypotf(p.x - Lm.x, p.z - Lm.z) < hypotf(p.x - Lp.x, p.z - Lp.z) ? Lm : Lp; };
    auto inward = [&](const V3& e) { return hypotf(e.x - Lm.x, e.z - Lm.z) < 1 ? dir : IcV{ -dir.x, -dir.z }; };   // along the line into the interchange
    const float Rmin = 30;
    std::vector<InfPiece> mid;
    {   InfPiece r = L[i0]; V3 P; IcV tP; crossOn(i0, true, P, tP);
        InfPiece keep = r; keep.b = P; keep.hb = 0;                     // the same curve up to P
        if (hypotf(P.x - r.a.x, P.z - r.a.z) >= 12) mid.push_back(keep); else { P = r.a; tP = { tStart[i0].x, tStart[i0].z }; }
        V3 E = nearer(P); IcBiarc(P, tP, E, inward(E), Rmin, r, mid); }
    {   InfPiece r = L[i1]; V3 Q; IcV tQ; crossOn(i1, false, Q, tQ);
        const bool keepIt = hypotf(r.b.x - Q.x, r.b.z - Q.z) >= 12;
        if (!keepIt) { Q = r.b; std::vector<V3> sh; V3 te; PieceShape(r.a, r.b, r.curve && !r.rev, tStart[i1], 4, sh, te); tQ = { te.x, te.z }; }
        V3 E = nearer(Q); IcV out = inward(E); out = { -out.x, -out.z };
        IcBiarc(E, out, Q, tQ, Rmin, r, mid);
        InfPiece keep = r; keep.a = Q; keep.ha = 0;                     // the same curve on from Q
        if (keepIt) mid.push_back(keep); }
    L.erase(L.begin() + i0, L.begin() + i1 + 1);
    L.insert(L.begin() + i0, mid.begin(), mid.end());
    return true;
}

// Interchanges where the route crosses itself (user 2026-12-02: "where the highway crosses a road it builds a plain
// crossroads, not the interchange"): the later stretch goes over the earlier one, with the parallel line both roads are
// pairs. Tried as a medium cloverleaf, a small one, then a small diamond - the first that the straight stretches round
// the crossing can take.
static void IcAutoSelf(std::vector<InfPiece>& route, std::vector<InfPiece>* route2, std::vector<eng::InstantJob>& extra) {
    const bool par = route2 && !route2->empty();
    if (par && g_infParallelDist < 20) { Log("interchange self: the parallel line is under 20 m off - no interchanges at the route's own crossings"); return; }
    int sType = g_icType, sSize = g_icSize; float sAng = g_icAngle, sSt = g_icStretch, sRad = g_icRadius, sDir = g_icDir; V3 sC = g_icC;
    bool sEx = g_icExisting, sPl = g_icPlaced, sDual = g_icDual, sMD = g_icMainDual; float sDD = g_icDualD;
    const int sKind = g_icKind, sOwK = g_icOneWayKind; const bool sOw = g_icOneWay; g_icKind = -1; g_icOneWay = g_infOneWay && par; g_icOneWayKind = g_infOneWayKind;
    float ps = 1;                                                   // the parallel line: left (+1) / right (-1) of the route
    if (par) { const InfPiece& r0 = route[route.size() / 2]; IcV t = icNorm({ r0.b.x - r0.a.x, r0.b.z - r0.a.z }); float bd = 1e9f;
        for (auto& q : *route2) { float dd = hypotf(q.a.x - r0.a.x, q.a.z - r0.a.z); if (dd < bd) { bd = dd; ps = icDot({ q.a.x - r0.a.x, q.a.z - r0.a.z }, { -t.z, t.x }) >= 0 ? 1.0f : -1.0f; } } }
    std::vector<V3> tried; int made = 0, skipped = 0;
    for (int pass = 0; pass < 20; ++pass) {
        bool found = false;
        for (size_t k = 0; k < route.size() && !found; ++k) for (size_t q = k + 2; q < route.size() && !found; ++q) {
            const InfPiece P = route[k], Q = route[q];
            if (P.bridge || P.tunnel || P.join || Q.bridge || Q.tunnel || Q.join) continue;
            float t, u; if (!SegCross(P.a, P.b, Q.a, Q.b, t, u)) continue;
            V3 X{ P.a.x + (P.b.x - P.a.x) * t, 0, P.a.z + (P.b.z - P.a.z) * t };
            bool seen = false; for (auto& d : tried) if (hypotf(d.x - X.x, d.z - X.z) < 60) seen = true;
            if (seen) continue;
            tried.push_back(X);
            IcV m = icNorm({ P.b.x - P.a.x, P.b.z - P.a.z }), sd = icNorm({ Q.b.x - Q.a.x, Q.b.z - Q.a.z });
            float th = atan2f(m.x * sd.z - m.z * sd.x, icDot(m, sd)); int flip = 1;
            if (th < 0) { sd = { -sd.x, -sd.z }; th += kPi; flip = -1; }   // the second road taken the other way: 0..180
            if (th < kPi / 6 || th > 5 * kPi / 6) { ++skipped; Log("interchange self: crossing at %.0f %.0f at %.0f deg - too flat", X.x, X.z, th * 180 / kPi); continue; }
            const float D = par ? g_infParallelDist : 0;
            const float p1 = ps, p2 = ps * flip;                    // the parallel line's side of each road (its direction)
            IcV nM{ -m.z, m.x }, nS{ -sd.z, sd.x }, C{ X.x, X.z };
            if (par) { float a = p2 * D / 2 / icDot(m, nS), b = p1 * D / 2 / icDot(sd, nM); C = icAdd(icAdd(C, m, a), sd, b); }
            bool ok = false;
            for (int variant = 0; variant < 3 && !ok; ++variant) {
                g_icType = variant < 2 ? IC_CLOVER : IC_DIAMOND; IcSetSize(variant == 0 ? 1 : 0);   // (sizes: 0 small, 1 medium = the former small)
                g_icMainDual = g_icDual = par; g_icDualD = D; g_icExisting = false; g_icPlaced = true;
                g_icC = { C.x, 0, C.z }; g_icDir = atan2f(m.z, m.x) * 180 / kPi; g_icAngle = th * 180 / kPi;
                IcShape();
                // the through lines' ends: (road, side) -> min / max along it
                struct LineEnd { float lo = 1e9f, hi = -1e9f; };
                std::map<std::pair<int, int>, LineEnd> ends;
                for (auto& pc : g_icPieces) if (pc.road == 0 || pc.road == 1) {
                    IcV dir = pc.road == 0 ? m : sd, n = pc.road == 0 ? nM : nS;
                    for (const V3* e : { &pc.a, &pc.b }) { IcV v{ e->x - C.x, e->z - C.z }; float al = icDot(v, dir), off = icDot(v, n);
                        int side = !par ? 0 : off >= 0 ? 1 : -1; auto& E = ends[{ pc.road, side }]; E.lo = std::min(E.lo, al); E.hi = std::max(E.hi, al); }
                }
                auto lineCut = [&](std::vector<InfPiece>& L, int road, int side) {
                    auto it = ends.find({ road, side }); if (it == ends.end()) return false;
                    IcV dir = road == 0 ? m : sd, n = road == 0 ? nM : nS; IcV o = icAdd(C, n, side * D / 2);
                    V3 A, B;
                    if (!IcCutRouteLine(L, o, dir, it->second.lo, it->second.hi, A, B)) { Log("interchange self: variant %d - line %d/%d (%.0f m) not found along the route, or the route ends inside", variant, road, side, it->second.hi - it->second.lo); return false; }
                    g_infJoints.push_back(A); g_infJoints.push_back(B); return true;
                };
                std::vector<InfPiece> r1 = route, r2 = par ? *route2 : std::vector<InfPiece>{};
                size_t nj = g_infJoints.size();
                ok = lineCut(r1, 0, par ? (int)-p1 : 0) && lineCut(r1, 1, par ? (int)-p2 : 0) && (!par || (lineCut(r2, 0, (int)p1) && lineCut(r2, 1, (int)p2)));
                if (!ok) { g_infJoints.resize(nj); continue; }
                route.swap(r1); if (par) route2->swap(r2);
                for (auto& pc : g_icPieces) Log("icpiece road %d%s%s %.0f %.0f -> %.0f %.0f h %.1f %.1f", pc.road, pc.bridge ? " bridge" : "", pc.curve ? " arc" : "", pc.a.x, pc.a.z, pc.b.x, pc.b.z, pc.ha, pc.hb);
                IcJobs(g_icPieces, g_icC, extra); ++made; found = true;
                Log("interchange self: type %d size %d at %.0f %.0f, crossing %.0f deg%s, %d pieces", g_icType, g_icSize, C.x, C.z, th * 180 / kPi, par ? ", both roads dual" : "", (int)g_icPieces.size());
            }
            if (!ok) ++skipped;
        }
        if (!found) break;
    }
    g_icType = sType; g_icAngle = sAng; g_icDir = sDir; g_icC = sC; g_icExisting = sEx; g_icPlaced = sPl; g_icDual = sDual; g_icMainDual = sMD; g_icDualD = sDD;
    IcSetSize(sSize); g_icStretch = sSt; g_icRadius = sRad; g_icKind = sKind; g_icOneWay = sOw; g_icOneWayKind = sOwK;
    if (sPl) IcGenerate(); else g_icPieces.clear();
    if (made || skipped) Log("interchange self: %d interchanges at the route's own crossings, %d crossings left as junctions", made, skipped);
}

// the main road follows a built road near the centre: its direction, the centre on its axis, its bends (the axis traced
// along it either way) and its twin line when it is a pair (user 2026-12-04: the plan stood straight and 45 m wide
// beside a built curved pair 22 m apart)
static void IcAlignToRoad() {
    std::vector<std::vector<V3>> L; eng::ListNetLines(g_icRail ? 0xf908 : 0xf7a0, L);
    g_icAxis.clear(); g_icAxisS.clear(); g_icMainD = 0;
    // the nearest point of a built line to p within maxd, its direction turned along pref (|cos| > 0.9 to pref, or any)
    auto nearest = [&](IcV p, float maxd, IcV pref, IcV& q, IcV& dir) {
        float bd = maxd; bool f = false;
        for (auto& l : L) for (size_t k = 0; k + 1 < l.size(); ++k) {
            float dx = l[k + 1].x - l[k].x, dz = l[k + 1].z - l[k].z, l2 = dx * dx + dz * dz; if (l2 < 0.25f) continue;
            IcV dd = icNorm({ dx, dz }); if (icLen(pref) > 0.5f && fabsf(icDot(dd, pref)) < 0.9f) continue;
            float t = std::clamp(((p.x - l[k].x) * dx + (p.z - l[k].z) * dz) / l2, 0.0f, 1.0f);
            IcV c{ l[k].x + dx * t, l[k].z + dz * t }; float d = icLen(icAdd(c, p, -1));
            if (d < bd) { bd = d; q = c; dir = icLen(pref) > 0.5f && icDot(dd, pref) < 0 ? IcV{ -dd.x, -dd.z } : dd; f = true; }
        }
        return f; };
    IcV q1, d1; if (!nearest({ g_icC.x, g_icC.z }, 30, { 0, 0 }, q1, d1)) { g_icExisting = false; return; }
    const float bd = icLen(icAdd(q1, { g_icC.x, g_icC.z }, -1));
    IcV n1{ -d1.z, d1.x };
    // the twin: the nearest line parallel to it 12..80 m off either side
    float off = 0;
    if (!g_icRail) for (float o = 12; o <= 80 && off == 0; o += 1) for (float sd : { -1.0f, 1.0f }) {
        IcV q2, d2; if (nearest(icAdd(q1, n1, sd * o), 1.5f, d1, q2, d2)) { off = sd * fabsf(icDot(icAdd(q2, q1, -1), n1)); break; } }
    // line 1 traced either way in 10 m steps, the axis beside it at off / 2
    std::vector<IcV> fw{ q1 }, bw; std::vector<IcV> fwd{ d1 }, bwd;
    for (int sd : { 1, -1 }) {
        IcV cur = q1, dir = sd > 0 ? d1 : IcV{ -d1.x, -d1.z };
        for (int k = 0; k < 50; ++k) { IcV q, d; if (!nearest(icAdd(cur, dir, 10), 6, dir, q, d)) break;
            if (icLen(icAdd(q, cur, -1)) < 3) break; cur = q; dir = d;
            if (sd > 0) { fw.push_back(q); fwd.push_back(d); } else { bw.push_back(q); bwd.push_back({ -d.x, -d.z }); } }
    }
    std::vector<IcV> pts, dirs; for (size_t k = bw.size(); k-- > 0;) { pts.push_back(bw[k]); dirs.push_back(bwd[k]); }
    const size_t i0 = pts.size(); pts.insert(pts.end(), fw.begin(), fw.end()); dirs.insert(dirs.end(), fwd.begin(), fwd.end());
    for (size_t k = 0; k < pts.size(); ++k) g_icAxis.push_back(icAdd(pts[k], { -dirs[k].z, dirs[k].x }, off / 2));
    g_icAxisS.assign(g_icAxis.size(), 0);
    for (size_t k = i0 + 1; k < g_icAxis.size(); ++k) g_icAxisS[k] = g_icAxisS[k - 1] + icLen(icAdd(g_icAxis[k], g_icAxis[k - 1], -1));
    for (size_t k = i0; k-- > 0;) g_icAxisS[k] = g_icAxisS[k + 1] - icLen(icAdd(g_icAxis[k + 1], g_icAxis[k], -1));
    if (g_icAxis.size() < 2) { g_icAxis.clear(); g_icAxisS.clear(); }
    const IcV C = icAdd(q1, n1, off / 2);
    g_icC.x = C.x; g_icC.z = C.z; g_icDir = atan2f(d1.z, d1.x) * 180 / kPi;
    {   std::vector<eng::NetPiece> NP; std::vector<eng::NetNode> NN; eng::ListNetPieces(0xf7a0, NP, NN); float bt = 1e9f; g_icMainOneLane = false;
        for (auto& np : NP) for (auto& q : np.pts) { float d = hypotf(q.x - q1.x, q.z - q1.z); if (d < bt) { bt = d; g_icMainOneLane = np.type == 8; } } }
    if (off != 0) { g_icMainDual = true; g_icMainD = fabsf(off); }
    else g_icMainDual = false;
    Log("interchange: main road = the built road %.1f m away, direction %.0f deg, %s, axis traced %.0f m back / %.0f m on",
        bd, g_icDir, off != 0 ? (g_icMainOneLane ? "a one-lane pair" : "a pair") : (g_icMainOneLane ? "single one-lane" : "single"), g_icAxis.empty() ? 0.0f : -g_icAxisS.front(), g_icAxis.empty() ? 0.0f : g_icAxisS.back());
    if (off != 0) Log("interchange: its lines %.1f m apart", fabsf(off));
    g_icExisting = true;
}

// the handles on the map (user 2026-12-13: "drag it and move it where needed, not as it came"): the frame of the whole
// interchange and every joint of its pieces
static std::vector<std::pair<int, V3>> IcHandles() {
    std::vector<std::pair<int, V3>> H;
    const float a = g_icDir * kPi / 180, th = g_icAngle * kPi / 180;
    const IcV C{ g_icC.x, g_icC.z }, m{ cosf(a), sinf(a) }, n{ -m.z, m.x }, s{ cosf(a + th), sinf(a + th) };
    float rm = 30, rn = 30, rs = 30;
    for (auto& p : g_icPieces) if (!p.arm) for (const V3* w : { &p.a, &p.b }) {
        const IcV d{ w->x - C.x, w->z - C.z }; rm = std::max(rm, fabsf(icDot(d, m))); rn = std::max(rn, fabsf(icDot(d, n))); rs = std::max(rs, fabsf(icDot(d, s))); }
    H.push_back({ 0, icW(C) });
    H.push_back({ 1, icW(icAdd(C, m, rm + 20)) });
    H.push_back({ 2, icW(icAdd(C, s, rs + 20)) });
    H.push_back({ 3, icW(icAdd(icAdd(C, m, -rm * 0.7f), n, -rn - 20)) });
    if (!g_icBuilt) for (size_t k = 0; k < g_icNodes.size(); ++k) if (icLen(icAdd(g_icNodes[k], C, -1)) > 8) H.push_back({ 100 + (int)k, icW(g_icNodes[k]) });
    for (auto& h : H) h.second.y = g_icSurf.At(h.second.x, h.second.z) + 0.5f;
    return H;
}
static void IcHandlesTick() {
    static ImVec2 from; static bool moved; static V3 last; static float grab, st0, r0, rr0;
    if (!g_icOpen || !g_icPlaced || g_icPieces.empty()) { g_icHover = g_icDrag = -1; return; }
    ImGuiIO& io = ImGui::GetIO();
    if (g_icDrag < 0) {
        g_icHover = -1;
        if (io.WantCaptureMouse) return;
        for (auto& h : IcHandles()) { ImVec2 s; if (Proj(h.second, s) && hypotf(s.x - io.MousePos.x, s.y - io.MousePos.y) < (h.first < 100 ? 14.0f : 10.0f)) { g_icHover = h.first; break; } }
        if (g_icHover < 0) return;
        static const char* kTip[] = { "Тяните — перенести развязку", "Тяните — повернуть главную дорогу", "Тяните — угол пересечения", "Тяните — размер" };
        ImGui::SetTooltip("%s", T(g_icHover < 4 ? kTip[g_icHover] : "Тяните — изменить форму"));
        V3 hit;
        if (!ImGui::IsMouseClicked(0) || !eng::ScreenToTerrain(io.MousePos.x, io.MousePos.y, io.DisplaySize.x, io.DisplaySize.y, hit)) return;
        g_icDrag = g_icHover; from = io.MousePos; moved = false; last = hit;
        grab = std::max(5.0f, hypotf(hit.x - g_icC.x, hit.z - g_icC.z)); st0 = g_icStretch; r0 = g_icRadius; rr0 = g_icRRadius;
        return;
    }
    if (!ImGui::IsMouseDown(0)) {
        if (g_icDrag == 0 && moved) { IcAlignToRoad(); IcGenerate(); }      // dropped by a road: set on it
        g_icDrag = -1; return;
    }
    V3 hit;
    if (!moved && hypotf(io.MousePos.x - from.x, io.MousePos.y - from.y) < 4) return;   // (a click moves nothing)
    if (!eng::ScreenToTerrain(io.MousePos.x, io.MousePos.y, io.DisplaySize.x, io.DisplaySize.y, hit) || (moved && hypotf(hit.x - last.x, hit.z - last.z) < 0.5f)) return;
    moved = true; last = hit;
    const IcV d{ hit.x - g_icC.x, hit.z - g_icC.z };
    const float a = g_icDir * kPi / 180; const IcV m{ cosf(a), sinf(a) }, n{ -m.z, m.x };
    if (g_icDrag == 0) { g_icC = hit; g_icExisting = false; g_icAxis.clear(); g_icAxisS.clear(); }
    else if (g_icDrag == 1) g_icDir = atan2f(d.z, d.x) * 180 / kPi;
    else if (g_icDrag == 2) { float th = fabsf(atan2f(icDot(d, n), icDot(d, m))) * 180 / kPi; g_icAngle = std::clamp(th > 90 ? 180 - th : th, 30.0f, 90.0f); }
    else if (g_icDrag == 3) { const float f = icLen(d) / grab; g_icStretch = std::clamp(st0 * f, 0.45f, 2.0f); g_icRadius = std::clamp(r0 * f, 20.0f, 90.0f); g_icRRadius = std::clamp(rr0 * f, 120.0f, 600.0f); }
    else if (g_icDrag - 100 < (int)g_icNodesBase.size()) {
        IcV o = icAdd({ hit.x, hit.z }, g_icNodesBase[g_icDrag - 100], -1);
        const float l = icLen(o); if (l > 150) o = { o.x * 150 / l, o.z * 150 / l };
        g_icEdit[g_icDrag - 100] = { icDot(o, m), icDot(o, n) };
    }
    IcGenerate();
}

void IcPicking() {
    if (!g_icPick) { IcHandlesTick(); return; }
    g_icHover = g_icDrag = -1;
    ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsMouseClicked(1)) { g_icPick = false; return; }
    V3 hit; if (io.WantCaptureMouse || !eng::ScreenToTerrain(io.MousePos.x, io.MousePos.y, io.DisplaySize.x, io.DisplaySize.y, hit)) return;
    ImGui::GetForegroundDrawList()->AddText(ImVec2(io.MousePos.x + 18, io.MousePos.y + 10), IM_COL32(255, 255, 255, 255), T("Клик — центр развязки (на дороге — по ней)   ПКМ — отмена"));
    if (ImGui::IsMouseClicked(0)) {
        g_icC = hit; g_icPlaced = true; g_icPick = false;
        IcAlignToRoad();
        IcGenerate();
    }
}

// test: every ictest writes its pieces as drawn (arcs as built) to DistrictPlanner.icpieces.txt - "road bridge ha hb x z x z ..."
// (tools/ic_draw.py renders it: shapes can be checked without screenshots)
static void IcDumpPieces() {
    FILE* f = _wfopen((GameDir() + L"DistrictPlanner.icpieces.txt").c_str(), L"w"); if (!f) return;
    fprintf(f, "# type %d centre %.1f %.1f\n", g_icType, g_icC.x, g_icC.z);
    V3 tPrev{ 0, 0, 0 }, endPrev{ 1e9f, 0, 1e9f };
    for (auto& p : g_icPieces) {
        const bool cont = hypotf(p.a.x - endPrev.x, p.a.z - endPrev.z) < 0.5f;
        std::vector<V3> shape; V3 tEnd; PieceShape(p.a, p.b, p.curve && cont, tPrev, 12, shape, tEnd); tPrev = tEnd; endPrev = p.b;
        fprintf(f, "%d %d %.1f %.1f", p.road, (int)p.bridge, p.ha, p.hb);
        for (auto& w : shape) fprintf(f, " %.1f %.1f", w.x - g_icC.x, w.z - g_icC.z);
        fprintf(f, "\n");
    }
    fclose(f);
}
void IcDraw() {
    if (!g_icOpen || g_icPieces.empty()) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    V3 tPrev{ 0, 0, 0 }, endPrev{ 1e9f, 0, 1e9f };
    for (auto& p : g_icPieces) {
        const bool cont = hypotf(p.a.x - endPrev.x, p.a.z - endPrev.z) < 0.5f;
        std::vector<V3> shape; V3 tEnd; PieceShape(p.a, p.b, p.curve && cont, tPrev, 6, shape, tEnd); tPrev = tEnd; endPrev = p.b;   // arcs as built
        std::vector<V3> seg;
        for (int k = 0; k <= 6; ++k) { V3 w = shape[k]; w.y = g_icSurf.At(w.x, w.z) + p.ha + (p.hb - p.ha) * k / 6 + 0.5f; seg.push_back(w); }
        ImU32 col = p.bridge ? IM_COL32(70, 140, 230, 220) : p.road == 2 ? IM_COL32(255, 200, 60, 200) : p.ha > 1 || p.hb > 1 ? IM_COL32(240, 150, 40, 200) : IM_COL32(255, 140, 30, 175);
        const bool refused = PlanBad(p.a, p.b); if (refused) col = IM_COL32(255, 20, 20, 255);   // the game would not take it
        DrawBand(dl, seg, g_icRail ? 5.0f : RoadDrawW(kInfRoads[g_infKind].type) * (p.road == 2 ? 0.75f : 1.0f), col);
        if (refused) { V3 mw = shape[3]; mw.y = g_icSurf.At(mw.x, mw.z) + 2; ImVec2 c; if (Proj(mw, c)) {
            dl->AddCircleFilled(c, 9, IM_COL32(255, 255, 255, 230)); dl->AddLine({ c.x - 5, c.y - 5 }, { c.x + 5, c.y + 5 }, IM_COL32(220, 0, 0, 255), 3); dl->AddLine({ c.x - 5, c.y + 5 }, { c.x + 5, c.y - 5 }, IM_COL32(220, 0, 0, 255), 3); } }
    }
    static const ImU32 kCol[] = { IM_COL32(40, 110, 220, 255), IM_COL32(240, 130, 20, 255), IM_COL32(240, 210, 30, 255), IM_COL32(50, 170, 80, 255) };
    for (auto& h : IcHandles()) {
        ImVec2 c; if (!Proj(h.second, c)) continue;
        const bool hot = h.first == g_icHover || h.first == g_icDrag;
        const float r = h.first < 4 ? (hot ? 13.0f : 10.0f) : (hot ? 7.0f : 4.5f);
        dl->AddCircleFilled(c, r, h.first < 4 ? kCol[h.first] : IM_COL32(255, 255, 255, 235));
        dl->AddCircle(c, r, h.first < 4 ? IM_COL32(255, 255, 255, 255) : IM_COL32(30, 30, 30, 255), 0, 1.5f);
    }
}
// the interchange's pieces for the plan check (transport.inl): as they would be built, raised ones left untested
static void PlanJobsIc(std::vector<eng::InstantJob>& out) {
    if (g_icPieces.empty() || g_icRail || !g_icPlaced) return;
    std::vector<eng::InstantJob> js; IcJobs(g_icPieces, g_icC, js);
    for (auto& j : js) { if (j.kind != 1) continue; eng::InstantJob q = j; q.kind = 18; q.oneWay = 0;
        if (q.lineType == 10 || fabsf(j.ha) > 0.5f || fabsf(j.hb) > 0.5f) q.kind = 0;   // (bridges not tested: false refusals)
        else if (!GroundReady(j.a, j.b, eng::TerrainHeight(j.a.x, j.a.z) + j.ha, eng::TerrainHeight(j.b.x, j.b.z) + j.hb)) q.kind = 0;
        if (q.lineType == 10) { q.ha = j.ha; q.hb = j.hb; } else { q.ha = q.hb = 0; }
        out.push_back(q); }
}

// Icons of the kinds (user 2026-12-10: "tell them apart without reading"): a top view drawn in code in the style of the
// Dutch Wikimedia schematics (Knooppunt_*.png, docs/interchanges.md): blue roads with a light edge, the upper road drawn
// over the lower one with red bridge marks. Main road across, second road up-down, y down; unit square [-1, 1].
static void IcIcon(ImDrawList* dl, ImVec2 o, float sz, int type, bool rail) {
    const float h = sz / 2, cx = o.x + h, cy = o.y + h, k = h * 0.92f;
    auto P = [&](float x, float y) { return ImVec2(cx + x * k, cy + y * k); };
    const float w = std::max(2.0f, sz / 20);
    const ImU32 edge = IM_COL32(190, 200, 240, 255), fill = rail ? IM_COL32(120, 95, 75, 255) : IM_COL32(60, 85, 190, 255), mark = IM_COL32(225, 70, 50, 255);
    auto line = [&](std::vector<ImVec2> pts, float th) {
        dl->AddPolyline(pts.data(), (int)pts.size(), edge, 0, th + 2);
        dl->AddPolyline(pts.data(), (int)pts.size(), fill, 0, th); };
    auto seg = [&](float x1, float y1, float x2, float y2, float th = 0) { line({ P(x1, y1), P(x2, y2) }, th > 0 ? th : w); };
    auto arc = [&](float ox, float oy, float r, float a0, float a1, float th = 0) {   // degrees, y down
        std::vector<ImVec2> pts; const int n = std::max(6, (int)(fabsf(a1 - a0) / 10));
        for (int q = 0; q <= n; ++q) { const float a = (a0 + (a1 - a0) * q / n) * kPi / 180; pts.push_back(P(ox + cosf(a) * r, oy + sinf(a) * r)); }
        line(pts, th > 0 ? th : w * 0.8f); };
    auto bridge = [&](float x, float y, bool vertical, float half = 0.16f) {   // red edges of a bridge carrying a road over
        const float e = (w / 2 + 2) / k;
        if (vertical) { dl->AddLine(P(x - e, y - half), P(x - e, y + half), mark, 2); dl->AddLine(P(x + e, y - half), P(x + e, y + half), mark, 2); }
        else { dl->AddLine(P(x - half, y - e), P(x + half, y - e), mark, 2); dl->AddLine(P(x - half, y + e), P(x + half, y + e), mark, 2); } };
    auto over = [&]() { seg(0, -1, 0, 1, w * 1.2f); bridge(0, 0, true); };       // the second road over the main one
    auto loop = [&](int i, int j) { arc(i * 0.24f, j * 0.24f, 0.17f, 0, 360); };
    auto outer = [&](int i, int j) {   // outer ramp of a cloverleaf quadrant: a concave arc from far out on one road to the other
        const float a0 = i > 0 ? 180.0f : 0.0f, a1 = j > 0 ? 270.0f : 90.0f; float b = a1; if (fabsf(b - a0) > 180) b -= 360;
        arc(i * 1.0f, j * 1.0f, 0.8f, a0, b); };
    auto dramp = [&](int i, int j, float yEnd = 0.55f) { line({ P(i * 0.95f, j * 0.05f), P(i * 0.5f, j * 0.16f), P(i * 0.14f, j * yEnd) }, w * 0.8f); };
    auto ringArms = [&](float r, std::vector<float> arms) { for (float a : arms) { const float t = a * kPi / 180; seg(cosf(t) * r, -sinf(t) * r, cosf(t), -sinf(t)); } arc(0, 0, r, 0, 360, w); };
    dl->AddRectFilled(o, ImVec2(o.x + sz, o.y + sz), IM_COL32(235, 238, 230, 255), 4);
    if (rail) {
        if (type == IR_CROSS) { seg(-1, 0, 1, 0); over(); }
        else if (type == IR_BRANCH) { seg(-1, 0.3f, 1, 0.3f); arc(-0.5f, -1.6f, 1.9f, 90, 50); }
        else { seg(-1, 0.4f, 1, 0.4f); seg(0, -1, 0, -0.35f); arc(-0.75f, -0.35f, 0.75f, 0, 90); arc(0.75f, -0.35f, 0.75f, 180, 90); }
        return;
    }
    switch (type) {
    case IC_CROSS: seg(-1, 0, 1, 0); seg(0, -1, 0, 1); break;
    case IC_T: seg(-1, 0, 1, 0); seg(0, 0, 0, 1); arc(-0.45f, 0.45f, 0.45f, 270, 360); arc(0.45f, 0.45f, 0.45f, 270, 180); break;
    case IC_ROUND3: ringArms(0.38f, { 0, 180, -90 }); break;
    case IC_ROUND: ringArms(0.38f, { 0, 90, 180, 270 }); break;
    case IC_ROUND5: ringArms(0.38f, { 0, 72, 144, 216, 288 }); break;
    case IC_ROUND6: ringArms(0.38f, { 0, 60, 120, 180, 240, 300 }); break;
    case IC_OVERPASS: seg(-1, 0, 1, 0); over(); break;
    case IC_HALFDIAMOND: seg(-1, 0, 1, 0); dramp(-1, -1); dramp(1, -1); over(); break;
    case IC_DIAMOND: seg(-1, 0, 1, 0); for (int i : { -1, 1 }) for (int j : { -1, 1 }) dramp(i, j); over(); break;
    case IC_RING3: seg(-1, 0, 1, 0); arc(0, 0, 0.5f, 0, 360, w); bridge(-0.5f, 0, true, 0.12f); bridge(0.5f, 0, true, 0.12f);
        for (int i : { -1, 1 }) for (int j : { -1, 1 }) seg(i * 0.95f, j * 0.06f, cosf(40 * kPi / 180) * 0.5f * i, sinf(40 * kPi / 180) * 0.5f * j, w * 0.7f);
        seg(0, -1, 0, 1, w * 1.2f); bridge(0, 0, true, 0.1f); bridge(0, -0.5f, false, 0.1f); bridge(0, 0.5f, false, 0.1f); break;
    case IC_DUMBBELL: seg(-1, 0, 1, 0); for (int i : { -1, 1 }) for (int j : { -1, 1 }) dramp(i, j, 0.5f); over();
        for (int j : { -1, 1 }) arc(0, j * 0.6f, 0.17f, 0, 360, w); break;
    case IC_TRUMPET: seg(-1, 0, 1, 0); arc(-0.45f, 0.45f, 0.45f, 270, 360); arc(0.45f, 0.45f, 0.45f, 270, 180);
        seg(0, 1, 0, -0.5f, w * 1.2f); arc(-0.22f, -0.5f, 0.22f, 0, -270); bridge(0, 0, true); arc(0.55f, -0.55f, 0.55f, 180, 90); break;
    case IC_STAR3: case IC_STAR4: case IC_STAR5: case IC_STAR6: {
        std::vector<float> legs = type == IC_STAR3 ? std::vector<float>{ -90 } : type == IC_STAR4 ? std::vector<float>{ 90, -90 } : type == IC_STAR5 ? std::vector<float>{ 90, -120, -60 } : std::vector<float>{ 60, 120, -120, -60 };
        ringArms(0.45f, legs);
        for (int i : { -1, 1 }) for (int j : { -1, 1 }) line({ P(i * 0.95f, j * 0.04f), P(i * 0.6f, j * 0.12f), P(cosf(25 * kPi / 180) * 0.45f * i, sinf(25 * kPi / 180) * 0.45f * j) }, w * 0.8f);
        seg(-1, 0, 1, 0, w * 1.2f); bridge(-0.45f, 0, false, 0.12f); bridge(0.45f, 0, false, 0.12f); break; }
    case IC_PARCLO: case IC_PARCLO_B: case IC_CLOVER: case IC_CLOVERDIAG:
        seg(-1, 0, 1, 0);
        for (int i : { -1, 1 }) for (int j : { -1, 1 }) {
            if ((type == IC_PARCLO && j > 0) || (type == IC_PARCLO_B && j < 0)) continue;   // (icon top = the PARCLO side)
            if (type == IC_CLOVERDIAG && i * j < 0) { dramp(i, j); continue; }
            loop(i, j); outer(i, j); }
        over(); break;
    }
}
// the kinds as a grid of icons; the name and description of the hovered one in a tooltip
static bool IcIconGrid(int& sel, bool rail) {
    bool changed = false; const float sz = 52;
    const float avail = ImGui::GetContentRegionAvail().x, stepX = sz + ImGui::GetStyle().ItemSpacing.x + 6;
    const int perRow = std::max(1, (int)(avail / stepX));
    std::vector<IcGroup> groups = rail ? std::vector<IcGroup>{ { nullptr, { IR_CROSS, IR_BRANCH, IR_WYE } } } : kIcGroups;
    for (auto& g : groups) {
    if (g.name) ImGui::SeparatorText(T(g.name));
    for (int q = 0; q < (int)g.kinds.size(); ++q) {
        const int t = g.kinds[q];
        ImGui::PushID(t + (rail ? 100 : 0));
        if (q % perRow) ImGui::SameLine();
        if (ImGui::Button("##ic", ImVec2(sz + 6, sz + 6))) { sel = t; changed = true; }
        const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        IcIcon(dl, ImVec2(mn.x + 3, mn.y + 3), sz, t, rail);
        if (t == sel) dl->AddRect(mn, mx, IM_COL32(255, 200, 40, 255), 4.0f, 0, 3.0f);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s\n%s", T(rail ? kIrName[t] : kIcName[t]), T(rail ? kIrTip[t] : kIcTip[t]));
        ImGui::PopID();
    }
    }
    return changed;
}

void IcWindow() {
    if (!g_icOpen) return;
    ImGui::SetNextWindowSize(ImVec2(470, 520), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(760, 140), ImGuiCond_FirstUseEver);
    if (g_icEmbedded) { if (!g_infOpen) { g_icOpen = false; g_icEmbedded = false; } return; }   // shown in the infrastructure window's tab
    if (!ImGui::Begin(T("Развязки##dp_icross"), &g_icOpen, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; } WrapText(); TitleVersion(false);
    IcBody();
    ImGui::End();
}
void IcBody() {
    bool re = false;
    if (ImGui::RadioButton(T("дороги"), !g_icRail)) { g_icRail = false; re = true; }
    ImGui::SameLine(); if (ImGui::RadioButton(T("железная дорога"), g_icRail)) { g_icRail = true; re = true; }
    if (!g_icRail) {
        re |= IcIconGrid(g_icType, false);
        ImGui::TextUnformatted(T(kIcName[g_icType]));
        ImGui::TextWrapped("%s", T(kIcTip[g_icType]));
    } else {
        re |= IcIconGrid(g_icRType, true);
        ImGui::TextUnformatted(T(kIrName[g_icRType]));
        ImGui::TextWrapped("%s", T(kIrTip[g_icRType]));
    }
    ImGui::TextUnformatted(T("размер:"));
    for (int k = 0; k < kIcSizeN; ++k) { ImGui::SameLine(); if (ImGui::RadioButton(T(kIcSizeName[k]), g_icSize == k)) { IcSetSize(k); re = true; } }
    ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderFloat(NL(T("угол пересечения, °")), &g_icAngle, 30, 90, "%.0f");
    if (!g_icRail) {
        ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderFloat(NL(T("растянуть")), &g_icStretch, 0.6f, 2.0f, "%.2f");
        ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderFloat(NL(T("радиус петель / кольца, м")), &g_icRadius, 25, 90, "%.0f");
    } else { ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderFloat(NL(T("радиус дуг, м")), &g_icRRadius, 120, 600, "%.0f"); }
    ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderFloat(NL(T("направление главной дороги, °")), &g_icDir, -180, 180, "%.0f");
    ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderFloat(NL(T("высота моста, м")), &g_icHeight, 10, 14, "%.1f");
    ImGui::SetNextItemWidth(FitW(200)); if (ImGui::SliderFloat(NL(T("макс. уклон местности, %")), &g_icGrade, 0, 6, "%.0f")) { re = true; g_planHashDone = 0; }
    if (!g_icEdit.empty() && ImGui::Button(T("Сбросить форму"), ImVec2(200, 0))) { g_icEdit.clear(); re = true; }
    re |= ImGui::Checkbox(T("главная дорога уже построена (не строить её)"), &g_icExisting);
    if (!g_icRail) re |= ImGui::Checkbox(T("главная дорога двойная (две параллельные)"), &g_icMainDual);
    if (!g_icRail) re |= ImGui::Checkbox(T("вторая дорога двойная (две параллельные)"), &g_icDual);
    if (!g_icRail) ImGui::SetItemTooltip("%s", T("Шоссе из двух параллельных дорог: каждая идёт над главной по своему мосту, съезды примыкают к дороге со своей стороны."));
    if ((g_icDual || g_icMainDual) && !g_icRail) { ImGui::SetNextItemWidth(FitW(200)); re |= ImGui::SliderFloat(NL(T("расстояние между осями, м")), &g_icDualD, 22, 80, "%.0f"); }
    if (!g_icRail) {
        if (void* ic = Icon(kInfRoads[g_icKind >= 0 ? g_icKind : g_infKind].tool)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(26, 26)); FlowSameLine(); }
        ImGui::SetNextItemWidth(FitW(230));
        if (ImGui::BeginCombo(NL(T("полотно")), g_icKind < 0 ? T("как у трассы") : T(kInfRoads[g_icKind].name))) {
            if (ImGui::Selectable(T("как у трассы"), g_icKind < 0)) { g_icKind = -1; }
            for (int k = 0; k < (int)(sizeof(kInfRoads) / sizeof(kInfRoads[0])); ++k) {
                ImGui::PushID(k);
                if (void* ic = Icon(kInfRoads[k].tool)) { ImGui::Image((ImTextureID)(intptr_t)ic, ImVec2(24, 24)); FlowSameLine(); }
                if (ImGui::Selectable(T(kInfRoads[k].name), k == g_icKind, 0, ImVec2(0, 24))) g_icKind = k;
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        OneWayUi(g_icOneWay, g_icOneWayKind, kInfRoads[g_icKind >= 0 ? g_icKind : g_infKind], "Двойные дороги — каждая в свою сторону (правостороннее движение), съезды — по ходу движения. Одиночные дороги остаются двусторонними.");
    }
    ImGui::TextDisabled("%s", T(g_icRail ? "Вид пути и ж/д моста — как в прокладке трассы." : "Мост — как в прокладке трассы."));
    if (ImGui::Button(g_icPick ? T("Отмена") : T("Поставить на карту"), ImVec2(200, 0))) g_icPick = !g_icPick;
    FlowSameLine(BtnW(T("Построить"), false));
    ImGui::BeginDisabled(g_icPieces.empty() || eng::InstantBusy() || !eng::InstantSupported());
    if (ImGui::Button(T("Построить"), ImVec2(140, 0))) IcBuild();
    ImGui::EndDisabled();
    if (re && g_icPlaced) IcGenerate();
    if (!g_icNote.empty()) ImGui::TextWrapped("%s", g_icNote.c_str());
    ImGui::TextDisabled("%s", T("Цвет: оранжевый — дорога, тёмно-оранжевый — насыпь, синий — мост, жёлтый — съезды, ярко-красный с крестиком — игра на этой земле не построит."));
    if (g_planState == 1) ImGui::TextDisabled("%s", T("Проверка плана в игре…"));
    else if (g_planChecked > 0 && !g_icPieces.empty()) { char t[160]; snprintf(t, sizeof(t), T("Проверено в игре: %d кусков, не построит: %d"), g_planChecked, (int)g_planBad.size());
        if (g_planBad.empty()) ImGui::TextDisabled("%s", t); else ImGui::TextColored(ImVec4(0.85f, 0.1f, 0.1f, 1), "%s", t); }
    else if (g_icBuilt && !g_planBad.empty()) { char t[200]; snprintf(t, sizeof(t), T("Игра не приняла кусков: %d — они отмечены крестиком, достройте их вручную."), (int)g_planBad.size());
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.85f, 0.1f, 0.1f, 1)); ImGui::TextWrapped("%s", t); ImGui::PopStyleColor(); }
}

// Experiment (flag DistrictPlanner.overtest "height"): can a road cross over a built road? Variant A: ramps up to the
// height, a bridge piece over the lower road, ramp down. Variant B: one bridge piece from ground to ground.
static void OverpassTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.overtest";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy()) return;
    V3 c; if (!ViewCentre(c)) return;
    float h = 7; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%f", &h); fclose(f); } }
    if (!DeleteFileW(fn.c_str())) return;      // still open by its writer: next frame (a failed delete ran tests twice)
    std::vector<eng::InstantJob> jobs;
    auto road = [&](float x1, float z1, float x2, float z2, float ha, float hb, bool bridge) {
        eng::InstantJob j; j.kind = 1; const InfKind& k = bridge ? kInfBridgeKinds[3] : kInfRoads[2];
        j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.ha = ha; j.hb = hb;
        j.a = { c.x + x1, 0, c.z + z1 }; j.b = { c.x + x2, 0, c.z + z2 };
        j.a.y = eng::TerrainHeight(j.a.x, j.a.z); j.b.y = eng::TerrainHeight(j.b.x, j.b.z);
        jobs.push_back(j);
    };
    for (float ox : { -150.0f, 150.0f }) road(ox - 120, 0, ox + 120, 0, 0, 0, false);
    road(-150, -200, -150, -60, 0, h, false); road(-150, -60, -150, 60, h, h, true); road(-150, 60, -150, 200, h, 0, false);
    road(150, -80, 150, 80, 0, 0, true);
    Log("overpass test at %.0f %.0f: lower roads, A = ramps + bridge at %.1f m, B = bridge ground to ground", c.x, c.z, h);
    eng::QueueInstant(jobs);
}

// Test: DistrictPlanner.ictest "type angle stretch radius existing build" - an interchange at the view centre
// (existing 1: a main road is built first along x, then the interchange set on it as on a built road)
static bool g_icFreeSet = false; static float g_icFreeX = 0, g_icFreeZ = 0;   // the spot for the next ictest (the view flies there slowly)
static void IcTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.ictest";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy()) return;
    V3 c; if (!ViewCentre(c)) return;
    if (g_icFreeSet) { g_icFreeSet = false; c = { g_icFreeX, 0, g_icFreeZ }; c.y = eng::TerrainHeight(c.x, c.z); }
    int type = 0, existing = 0, build = 1; float ang = 90, stc = 1, rad = 40, dual = 0, bh = 0, dir = 0; int size = -1; float mdual = 0; int ow = -1;
    { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%d %f %f %f %d %d %f %f %d %f %f %d", &type, &ang, &stc, &rad, &existing, &build, &dual, &bh, &size, &dir, &mdual, &ow); fclose(f); } }
    g_icBh = bh; g_icRail = type >= 100;   // rail: 100 + its type
    g_icDual = dual > 0; if (dual > 0) g_icDualD = dual;
    g_icMainDual = mdual > 0; if (mdual > 0) g_icDualD = mdual;
    g_icOneWay = ow >= 0; if (ow >= 0) g_icOneWayKind = ow;
    if (!DeleteFileW(fn.c_str())) return;
    g_icType = std::clamp(type, 0, IC_N - 1); g_icAngle = ang; g_icStretch = stc; g_icRadius = rad; g_icDir = dir; g_icOpen = true;
    if (g_icRail) { g_icRType = std::clamp(type - 100, 0, IR_N - 1); g_icRRadius = rad; }
    if (size >= 0 && size < kIcSizeN) IcSetSize(size);
    g_icC = c; g_icPlaced = true; g_icExisting = false;
    if (existing == 2) IcAlignToRoad();   // 2: set on the built road at the view centre (its bends, its twin line)
    IcGenerate(); IcDumpPieces();
    Log("ictest: type %d", g_icType);
    if (build) IcBuild();
}

// test: DistrictPlanner.railarc "x z" - rail arcs turning 90 deg of radius 40 / 60 / 80 / 120 m, cut into pieces of 12 / 20 /
// 30 / 45 m (one row each, 150 m apart), the game's verdict per piece goes to the log ("instant build: ... BUILT / refused")
static void RailArcTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.railarc";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy()) return;
    float x0 = 0, z0 = 0; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%f %f", &x0, &z0); fclose(f); } }
    if (!DeleteFileW(fn.c_str())) return;
    std::vector<eng::InstantJob> jobs; const float Rs[4] = { 20, 25, 30, 35 }, Ls[4] = { 12, 20, 30, 45 };
    for (int ri = 0; ri < 4; ++ri) for (int li = 0; li < 4; ++li) {
        const float R = Rs[ri], Lp = Ls[li], ox = x0 + li * 260.0f, oz = z0 + ri * 260.0f;
        const int n = std::max(1, (int)lroundf(R * kPi / 2 / Lp));
        auto pt = [&](float x, float z) { V3 p{ x, 0, z }; p.y = eng::TerrainHeight(x, z); return p; };
        V3 prev = pt(ox, oz); V3 first = pt(ox + 60, oz);
        auto add = [&](V3 a, V3 b, bool curve) { eng::InstantJob j; j.kind = 1; j.mgr = 0xf908; const InfKind& k = kInfRails[g_infRailKind]; j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.a = a; j.b = b; j.curve = curve; jobs.push_back(j); };
        add(prev, first, false); prev = first;
        for (int q = 1; q <= n; ++q) { const float an = -kPi / 2 + (kPi / 2) * q / n; V3 p = pt(ox + 60 + R * cosf(an), oz + R + R * sinf(an)); add(prev, p, true); prev = p; }
        Log("railarc row R %.0f piece %.0f m: %d arc pieces at %.0f %.0f", R, Lp, n, ox, oz);
    }
    eng::QueueInstant(jobs);
}
// test: DistrictPlanner.arcone "x z" - for rail and for asphalt road, R 60 / 100 / 150 m: a straight of 60 m, then ONE arc piece
// turning 30 / 45 / 70 / 90 / 120 / 150 / 180 deg (user 2026-12-13: whole turns, no joint inside them). The verdict per piece and
// how near the built piece comes to the true circle go to the log ("arcone"); 420 m apart in x (angles) and z (kind, radius).
struct ArcOneCase { int kind; float R, ang, ox, oz; size_t job; };
static std::vector<ArcOneCase> g_arcOne; static bool g_arcOneWait = false;
static void ArcOneTest() {
    if (g_arcOneWait && !eng::InstantBusy()) {
        g_arcOneWait = false; std::vector<int> codes; eng::InstantResults(codes);
        for (auto& c : g_arcOne) {
            const int code = c.job < codes.size() ? codes[c.job] : -9;
            Log("arcone %s R %.0f turn %.0f deg: straight %s, arc piece %s", c.kind ? "rail" : "road", c.R, c.ang, c.job >= 1 && c.job - 1 < codes.size() && codes[c.job - 1] == 1 ? "built" : "refused", code == 1 ? "BUILT" : "refused");
            const float a = c.ang * kPi / 180; (void)a;
            eng::ArcShapeReport(c.kind ? 0xf908 : 0xf7a0, c.ox + 60, c.oz, c.ox + 60, c.oz + c.R, c.R, (int)(c.kind * 1000 + c.R + c.ang / 1000));
        }
        g_arcOne.clear(); return;
    }
    std::wstring fn = GameDir() + L"DistrictPlanner.arcone";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy() || g_arcOneWait) return;
    float x0 = 0, z0 = 0; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%f %f", &x0, &z0); fclose(f); } }
    if (!DeleteFileW(fn.c_str())) return;
    std::vector<eng::InstantJob> jobs; const float Rs[3] = { 60, 100, 150 }, As[7] = { 30, 45, 70, 90, 120, 150, 180 };
    auto pt = [&](float x, float z) { V3 p{ x, 0, z }; p.y = eng::TerrainHeight(x, z); return p; };
    for (int kind = 0; kind < 2; ++kind) for (int ri = 0; ri < 3; ++ri) for (int ai = 0; ai < 7; ++ai) {
        const float R = Rs[ri], ang = As[ai] * kPi / 180, ox = x0 + ai * 420.0f, oz = z0 + (kind * 3 + ri) * 420.0f;
        const InfKind& k = kind ? kInfRails[g_infRailKind] : kInfRoads[g_infKind];
        auto add = [&](V3 a, V3 b, bool curve) { eng::InstantJob j; j.kind = 1; j.mgr = kind ? 0xf908 : 0; j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.a = a; j.b = b; j.curve = curve; jobs.push_back(j); };
        const V3 first = pt(ox + 60, oz); add(pt(ox, oz), first, false);
        add(first, pt(ox + 60 + R * sinf(ang), oz + R - R * cosf(ang)), true);
        g_arcOne.push_back({ kind, R, As[ai], ox, oz, jobs.size() - 1 });
    }
    eng::QueueInstant(jobs); g_arcOneWait = true; Log("arcone: %zu cases at %.0f %.0f", g_arcOne.size(), x0, z0);
}
// test: DistrictPlanner.bridgeprobe "x1 z1 x2 z2 h1 h2 kind" (deck heights absolute) - the bridge is only asked of the game
// (nothing built) in variants: deck raised / lowered, drawn from the other end, ends pulled in, moved aside
static std::vector<std::string> g_bpLabels; static bool g_bpWait = false;
static void BridgeProbeTest() {
    if (g_bpWait && !eng::InstantBusy()) {
        g_bpWait = false; std::vector<int> codes; eng::InstantResults(codes);
        for (size_t i = 0; i < g_bpLabels.size() && i < codes.size(); ++i) Log("bridgeprobe %s: %s", g_bpLabels[i].c_str(), codes[i] == 1 ? "OK" : "refused");
        g_bpLabels.clear(); return;
    }
    std::wstring fn = GameDir() + L"DistrictPlanner.bridgeprobe";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy() || g_bpWait) return;
    float x1, z1, x2, z2, h1, h2; int kind = 1; { FILE* f = _wfopen(fn.c_str(), L"r"); if (!f) return; const int n = fscanf(f, "%f %f %f %f %f %f %d", &x1, &z1, &x2, &z2, &h1, &h2, &kind); fclose(f); if (n < 6) return; }
    if (!DeleteFileW(fn.c_str())) return;
    const InfKind& bk = kInfBridgeKinds[std::clamp(kind, 0, (int)INF_N(kInfBridgeKinds) - 1)];
    const float L = std::max(1.0f, hypotf(x2 - x1, z2 - z1)), ux = (x2 - x1) / L, uz = (z2 - z1) / L;
    std::vector<eng::InstantJob> jobs;
    for (float side : { 0.0f, 4.0f, -4.0f }) for (float in : { 0.0f, 3.0f }) for (float dh : { 0.0f, 0.5f, 1.5f, 3.0f, -1.0f }) for (int rev = 0; rev < 2; ++rev) {
        eng::InstantJob j; j.kind = 18; j.type = bk.tool; j.lineType = bk.type; j.sub = bk.sub;
        j.a = { x1 + ux * in - uz * side, 0, z1 + uz * in + ux * side }; j.b = { x2 - ux * in - uz * side, 0, z2 - uz * in + ux * side };
        const float ga = eng::TerrainHeight(j.a.x, j.a.z), gb = eng::TerrainHeight(j.b.x, j.b.z);
        j.ha = h1 + dh - ga; j.hb = h2 + dh - gb;
        char lb[160]; snprintf(lb, sizeof(lb), "side %+.0f in %.0f dh %+.1f %s (ground - deck at ends %.1f / %.1f)", side, in, dh, rev ? "reversed" : "forward", -j.ha, -j.hb);
        if (rev) { std::swap(j.a, j.b); std::swap(j.ha, j.hb); }
        g_bpLabels.push_back(lb); jobs.push_back(j);
    }
    eng::QueueInstant(jobs); g_bpWait = true; Log("bridgeprobe: %zu variants of %s %.0f %.0f -> %.0f %.0f at %.1f / %.1f", jobs.size(), bk.tool, x1, z1, x2, z2, h1, h2);
}
// test: DistrictPlanner.shapecheck - the planned route (both lines, arcs as the plan draws them) against the pieces the game built:
// per planned piece the farthest its shape is from any built point, the worst ones with positions, and the built points that no
// planned shape comes within 3 m of (spurs, stubs, leftovers) - user 2026-12-14: "the built bends are not the plan's"
static void ShapeCheckTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.shapecheck";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || !DeleteFileW(fn.c_str())) return;
    if (g_infRoute.empty()) { Log("shapecheck: no plan"); return; }
    std::vector<eng::NetPiece> BP; std::vector<eng::NetNode> BN; eng::ListNetPieces(g_infNet == 1 ? 0xf908 : 0xf7a0, BP, BN);
    struct Cell { std::vector<V3> pts; }; std::map<std::pair<int, int>, std::vector<V3>> grid; const float cs = 12;
    auto put = [&](std::map<std::pair<int, int>, std::vector<V3>>& g, const V3& p) { g[{ (int)floorf(p.x / cs), (int)floorf(p.z / cs) }].push_back(p); };
    auto densify = [&](const std::vector<V3>& pts, std::vector<V3>& out) { for (size_t i = 0; i + 1 < pts.size(); ++i) { const float L = hypotf(pts[i + 1].x - pts[i].x, pts[i + 1].z - pts[i].z); const int n = std::max(1, (int)(L / 2));
            for (int q = 0; q < n; ++q) out.push_back({ pts[i].x + (pts[i + 1].x - pts[i].x) * q / n, 0, pts[i].z + (pts[i + 1].z - pts[i].z) * q / n }); }
        if (!pts.empty()) out.push_back(pts.back()); };
    std::vector<V3> built; for (auto& b : BP) densify(b.pts, built);
    for (auto& p : built) put(grid, p);
    auto nearest = [&](const std::map<std::pair<int, int>, std::vector<V3>>& g, const V3& q) { float best = 1e9f; const int cx = (int)floorf(q.x / cs), cz = (int)floorf(q.z / cs);
        for (int dx = -2; dx <= 2; ++dx) for (int dz = -2; dz <= 2; ++dz) { auto f = g.find({ cx + dx, cz + dz }); if (f == g.end()) continue; for (auto& p : f->second) best = std::min(best, hypotf(p.x - q.x, p.z - q.z)); } return best; };
    struct Row { float dev; int line, k; V3 a, b; bool curve, bridge, tunnel; }; std::vector<Row> rows; std::map<std::pair<int, int>, std::vector<V3>> planGrid;
    int checked = 0, bad15 = 0, bad4 = 0;
    for (int line = 0; line < 2; ++line) { const std::vector<InfPiece>& L = line ? g_infRoute2 : g_infRoute; const auto S = InfShapes(L);
        for (size_t k = 0; k < L.size(); ++k) { std::vector<V3> dense; densify(S[k], dense); for (auto& p : dense) put(planGrid, p);
            if (L[k].bridge || L[k].tunnel) continue;       // (a bridge or tunnel is not a built line piece of the same list)
            float dev = 0; for (auto& p : dense) dev = std::max(dev, nearest(grid, p));
            ++checked; if (dev > 1.5f) ++bad15; if (dev > 4) ++bad4; rows.push_back({ dev, line, (int)k, L[k].a, L[k].b, L[k].curve, L[k].bridge, L[k].tunnel }); } }
    {   FILE* f = _wfopen((GameDir() + L"DistrictPlanner.shapecheck.txt").c_str(), L"w");      // for tools/shape_draw.py: P plan, B built, one point a line
        if (f) { for (int line = 0; line < 2; ++line) { const auto S = InfShapes(line ? g_infRoute2 : g_infRoute); for (size_t k = 0; k < S.size(); ++k) { std::vector<V3> d; densify(S[k], d); for (auto& p : d) fprintf(f, "P%d %d %.1f %.1f\n", line + 1, (int)k, p.x, p.z); } }
            for (auto& p : built) if (nearest(planGrid, p) < 60) fprintf(f, "B %.1f %.1f\n", p.x, p.z);
            fclose(f); } }
    std::sort(rows.begin(), rows.end(), [](const Row& x, const Row& y) { return x.dev > y.dev; });
    { int tv = 0, tc = 0; for (auto& q : g_infRoute) { if (q.curve) { ++tc; if (InfTrue(q)) ++tv; } } Log("shapecheck: %d of %d arcs of the main line carry the search's true headings", tv, tc); }
    Log("shapecheck: %d planned pieces, %d farther than 1.5 m from the built track, %d farther than 4 m", checked, bad15, bad4);
    for (size_t i = 0; i < rows.size() && i < 14; ++i) Log("  line %d piece %d%s: %.1f m off, %.0f %.0f -> %.0f %.0f", rows[i].line + 1, rows[i].k, rows[i].curve ? " arc" : "", rows[i].dev, rows[i].a.x, rows[i].a.z, rows[i].b.x, rows[i].b.z);
    {   int shown = 0, straight = 0, curved = 0;      // the built pieces of the route: straight (2 points / no bulge) or curved, with how far they bulge from their chord
        for (auto& bp : BP) { if (bp.pts.size() < 2) continue; const V3 &p0 = bp.pts.front(), &p1 = bp.pts.back(); const V3 mid{ (p0.x + p1.x) / 2, 0, (p0.z + p1.z) / 2 };
            if (nearest(planGrid, mid) > 12) continue;
            const float ch = std::max(0.1f, hypotf(p1.x - p0.x, p1.z - p0.z)); float bulge = 0, len = 0;
            for (size_t i = 0; i < bp.pts.size(); ++i) { bulge = std::max(bulge, fabsf((bp.pts[i].x - p0.x) * (p1.z - p0.z) - (bp.pts[i].z - p0.z) * (p1.x - p0.x)) / ch); if (i) len += hypotf(bp.pts[i].x - bp.pts[i - 1].x, bp.pts[i].z - bp.pts[i - 1].z); }
            if (bulge < 0.3f) ++straight; else ++curved;
            if (shown++ < 40) Log("  built piece %d pts, chord %.0f m, length %.0f m, bulge %.1f m: %.0f %.0f -> %.0f %.0f", (int)bp.pts.size(), ch, len, bulge, p0.x, p0.z, p1.x, p1.z); }
        Log("shapecheck: of the built pieces along the plan %d are straight and %d curved", straight, curved); }
    {   // kinks in the built track: a heading change of more than 3 deg within 6 m of the polyline (a round bend turns about 1 deg per 2 m)
        struct K { float ang; V3 at; }; std::vector<K> ks;
        for (auto& bp : BP) { if (bp.pts.size() < 5) continue; if (nearest(planGrid, bp.pts[bp.pts.size() / 2]) > 12) continue;
            for (size_t i = 2; i + 2 < bp.pts.size(); ++i) {
                const V3 &p0 = bp.pts[i - 2], &p1 = bp.pts[i], &p2 = bp.pts[i + 2]; const float l1 = hypotf(p1.x - p0.x, p1.z - p0.z), l2 = hypotf(p2.x - p1.x, p2.z - p1.z); if (l1 < 1 || l2 < 1) continue;
                const float h1 = atan2f(p1.z - p0.z, p1.x - p0.x), h2 = atan2f(p2.z - p1.z, p2.x - p1.x); float d = fabsf(h2 - h1); if (d > kPi) d = 2 * kPi - d;
                if (d * 57.3f > 3.0f && l1 + l2 < 14) ks.push_back({ d * 57.3f, p1 }); } }
        std::sort(ks.begin(), ks.end(), [](const K& x, const K& y) { return x.ang > y.ang; }); std::vector<K> shown;
        for (auto& k : ks) { bool dup = false; for (auto& q : shown) dup = dup || hypotf(k.at.x - q.at.x, k.at.z - q.at.z) < 25; if (!dup && shown.size() < 12) shown.push_back(k); }
        Log("shapecheck: %d kinks over 3 deg in the built track along the plan (distinct places listed)", (int)shown.size());
        for (auto& k : shown) Log("  kink %.1f deg at %.0f %.0f", k.ang, k.at.x, k.at.z); }
    int spur = 0; std::vector<V3> spurAt; for (size_t i = 0; i < built.size(); i += 3) if (nearest(planGrid, built[i]) > 3.0f) { ++spur; if (spurAt.size() < 400) spurAt.push_back(built[i]); }
    Log("shapecheck: %d of %d built sample points (every 3rd) have no planned shape within 3 m", spur, (int)built.size() / 3);
    std::vector<V3> shown; for (auto& p : spurAt) { bool close = false; for (auto& q : shown) close = close || hypotf(p.x - q.x, p.z - q.z) < 40; if (!close && shown.size() < 10) { shown.push_back(p); Log("  unplanned track near %.0f %.0f", p.x, p.z); } }
    {   // joins: a node with one piece is a dead end (a buffer stop); two of them under 1.5 m apart are two pieces standing end to end, NOT joined (user 2026-12-15)
        std::vector<int> ones; for (size_t i = 0; i < BN.size(); ++i) if (BN[i].deg == 1 && nearest(planGrid, BN[i].p) < 12) ones.push_back((int)i);
        auto atEnd = [&](const V3& p) { for (const auto* L : { &g_infRoute, &g_infRoute2 }) if (!L->empty()) for (const V3* e : { &L->front().a, &L->back().b }) if (hypotf(p.x - e->x, p.z - e->z) < 4) return true; return false; };
        int pairs = 0, lone = 0; std::vector<bool> used(ones.size(), false);
        for (size_t i = 0; i < ones.size(); ++i) for (size_t k = i + 1; k < ones.size(); ++k) { const V3 &p = BN[ones[i]].p, &q = BN[ones[k]].p;
            if (hypotf(p.x - q.x, p.z - q.z) < 1.5f) { used[i] = used[k] = true; if (pairs++ < 30) Log("  NOT JOINED: two pieces end to end at %.1f %.1f (heights %.1f %.1f, ground %.1f, apart %.2f m horizontally)", p.x, p.z, p.y, q.y, eng::TerrainHeight(p.x, p.z), hypotf(p.x - q.x, p.z - q.z)); } }
        for (size_t i = 0; i < ones.size(); ++i) if (!used[i] && !atEnd(BN[ones[i]].p)) { if (lone++ < 30) Log("  DEAD END at %.1f %.1f (height %.1f, ground %.1f)", BN[ones[i]].p.x, BN[ones[i]].p.z, BN[ones[i]].p.y, eng::TerrainHeight(BN[ones[i]].p.x, BN[ones[i]].p.z)); }
        Log("shapecheck: joins - %d pairs of pieces end to end but not joined, %d dead ends (not at the route's ends), %d nodes with one piece near the plan", pairs, lone, (int)ones.size()); }
    {   // tunnel mouths: the box is drawn only where the mouth stands above the ground (cover = ground - the built node's height)
        int seen = 0, total = 0;
        for (int line = 0; line < 2; ++line) for (auto& t : line ? g_infRoute2 : g_infRoute) if (t.tunnel) for (int e = 0; e < 2; ++e) { const V3& p = e ? t.b : t.a; int best = -1; float bd = 25.0f;   // (the built end may stand up to 25 m off: a mouth brought out to the ground)
            for (size_t i = 0; i < BN.size(); ++i) { const float d = hypotf(BN[i].p.x - p.x, BN[i].p.z - p.z); if (d < bd) { bd = d; best = (int)i; } }
            ++total; if (best < 0) { Log("  mouth %.0f %.0f: no built node within 25 m", p.x, p.z); continue; }
            const float g = eng::TerrainHeight(BN[best].p.x, BN[best].p.z), c = g - BN[best].p.y; const bool vis = c <= 0.5f; seen += vis;
            Log("  mouth %.0f %.0f (line %d): built %.0f m off, cover %.1f m, %s", p.x, p.z, line + 1, bd, c, vis ? "box above the ground" : "BURIED"); }
        Log("shapecheck: portals visible %d of %d mouths", seen, total); }
}
// test: DistrictPlanner.arcchain "x z mode" - a straight lead of 60 m and then ONE bend of R 100 turning 150 deg built as 5 arc pieces of 30 deg (the
// way a route builds bends): mode 0 as the route does, 1 with the planned start heading given to every arc (InstantJob::sdx), 2 as 1 with no lead
// straight. The built track's farthest distance from the true circle goes to the log ("arcchain")
static bool g_acWait = false; static float g_acX = 0, g_acZ = 0, g_acR = 100; static int g_acMode = 0; static float g_acBx = 0, g_acBz = 0; static float g_acStep = kPi / 6; static int g_acN = 5;
static void ArcChainTest() {
    if (g_acWait && !eng::InstantBusy()) {
        g_acWait = false; std::vector<eng::NetPiece> BP; std::vector<eng::NetNode> BN; eng::ListNetPieces(0xf908, BP, BN);
        if (g_acMode >= 4) { float bx = g_acX + 16, bz = g_acZ, dx = g_acBx - bx, dz = g_acBz - bz; const float ch = hypotf(dx, dz); float bulge = 0; int n2 = 0;
            for (auto& b : BP) for (auto& q : b.pts) if (q.x > bx + 1 && q.x < g_acBx - 1 && fabsf(q.z - g_acZ) < 100) { bulge = std::max(bulge, fabsf((q.x - bx) * dz - (q.z - bz) * dx) / ch); ++n2; }
            Log("arcchain mode %d: %d points, bulge of the 73 m arc %.2f m (expected 6.9 for a true arc, 0 when it came out straight)", g_acMode, n2, bulge); return; }
        const float cx = g_acX + 60, cz = g_acZ + g_acR; float dev = 0; int n = 0;
        for (auto& b : BP) for (auto& q : b.pts) { const float ang = atan2f(q.x - cx, cz - q.z); if (!(hypotf(q.x - g_acX, q.z - g_acZ) < 400 && q.x > g_acX + 55 && ang > 0.03f && ang < g_acN * g_acStep - 0.03f)) continue; dev = std::max(dev, fabsf(hypotf(q.x - cx, q.z - cz) - g_acR)); ++n; }
        Log("arcchain mode %d: %d built points on the bend, farthest %.2f m from the true circle", g_acMode, n, dev); return; }
    std::wstring fn = GameDir() + L"DistrictPlanner.arcchain";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy() || g_acWait) return;
    float x0 = 0, z0 = 0, stepDeg = 30, rad = 100; int mode = 0, cnt = 5; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%f %f %d %f %d %f", &x0, &z0, &mode, &stepDeg, &cnt, &rad); fclose(f); } }
    g_acStep = stepDeg * kPi / 180; g_acN = std::clamp(cnt, 1, 8); g_acR = rad;
    if (!DeleteFileW(fn.c_str())) return;
    auto pt = [&](float x, float z) { V3 p{ x, 0, z }; p.y = eng::TerrainHeight(x, z); return p; };
    const InfKind& k = kInfRails[g_infRailKind]; std::vector<eng::InstantJob> jobs; const float R = g_acR;
    auto add = [&](V3 a, V3 b, bool curve, float hx, float hz) { eng::InstantJob j; j.kind = 1; j.mgr = 0xf908; j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.a = a; j.b = b; j.curve = curve; j.sdx = hx; j.sdz = hz; jobs.push_back(j); };
    if (mode == 4 || mode == 5) {       // the route's failing case: a 16 m piece (mode 4: sent as an arc of the search, mode 5: straight) and then ONE arc of 73 m, tangent 0, chord 22.4 deg
        const V3 A1 = pt(x0, z0), B1 = pt(x0 + 16, z0), B2 = pt(x0 + 16 + 73 * cosf(0.391f), z0 + 73 * sinf(0.391f));
        add(A1, B1, mode == 4, 1, 0); add(B1, B2, true, 1, 0); eng::QueueInstant(jobs); g_acWait = true; g_acX = x0; g_acZ = z0; g_acMode = mode; g_acBx = B2.x; g_acBz = B2.z; Log("arcchain: mode %d at %.0f %.0f", mode, x0, z0); return;
    }
    if (mode == 3) {        // the route's reversed stretch: a standing straight at the END of the bend, then the arcs drawn backwards from it
        const float aE = g_acN * g_acStep; V3 E = pt(x0 + 60 + R * sinf(aE), z0 + R - R * cosf(aE)); const V3 F = pt(E.x + 60 * cosf(aE), E.z + 60 * sinf(aE));
        add(F, E, false, 0, 0); V3 prv = E;
        for (int q = g_acN; q >= 1; --q) { const float a1 = q * g_acStep, a0 = (q - 1) * g_acStep; const V3 p = pt(x0 + 60 + R * sinf(a0), z0 + R - R * cosf(a0));
            add(prv, p, true, cosf(a1 + kPi), sinf(a1 + kPi)); prv = p; }
        eng::QueueInstant(jobs); g_acWait = true; g_acX = x0; g_acZ = z0; g_acMode = mode; Log("arcchain: mode 3 at %.0f %.0f", x0, z0); return;
    }
    V3 prev = pt(x0, z0); if (mode != 2) { const V3 f = pt(x0 + 60, z0); add(prev, f, false, 0, 0); prev = f; }
    for (int q = 1; q <= g_acN; ++q) { const float a0 = (q - 1) * g_acStep, a1 = q * g_acStep;       // centre (x0 + 60, z0 + R), heading a0 at the start of piece q
        const V3 p = pt(x0 + 60 + R * sinf(a1), z0 + R - R * cosf(a1)); add(prev, p, true, mode ? cosf(a0) : 0, mode ? sinf(a0) : 0); prev = p; }
    eng::QueueInstant(jobs); g_acWait = true; g_acX = x0; g_acZ = z0; g_acMode = mode; Log("arcchain: mode %d at %.0f %.0f", mode, x0, z0);
}
// test: DistrictPlanner.railpar "x z" - pairs of parallel rails turning 90 deg to the left (a straight of 60 m, then an arc in
// pieces of 25 m, the second line on the inside, concentric): rows 0-5 radius 80 m with 3.5 / 4 / 4.5 / 5 / 6 / 8 m between
// the axes, rows 6-10 5 m apart with the outer radius 25 / 30 / 35 / 40 / 50 m; rows 200 m apart in z. Verdicts in the log.
static void RailParTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.railpar";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy()) return;
    float x0 = 0, z0 = 0; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%f %f", &x0, &z0); fclose(f); } }
    if (!DeleteFileW(fn.c_str())) return;
    const float Ds[11] = { 3.5f, 4, 4.5f, 5, 6, 8, 5, 5, 5, 5, 5 }, Rs[11] = { 80, 80, 80, 80, 80, 80, 25, 30, 35, 40, 50 };
    std::vector<eng::InstantJob> jobs;
    auto pt = [&](float x, float z) { V3 p{ x, 0, z }; p.y = eng::TerrainHeight(x, z); return p; };
    auto add = [&](V3 a, V3 b, bool curve) { eng::InstantJob j; j.kind = 1; j.mgr = 0xf908; const InfKind& k = kInfRails[g_infRailKind]; j.type = k.tool; j.lineType = k.type; j.sub = k.sub; j.a = a; j.b = b; j.curve = curve; jobs.push_back(j); };
    for (int row = 0; row < 11; ++row) {
        const float D = Ds[row], R = Rs[row], oz = z0 + row * 200.0f; const int n = std::max(2, (int)lroundf(R * kPi / 2 / 25));
        for (int line = 0; line < 2; ++line) {
            const float Rl = line ? R - D : R, zl = oz + (line ? D : 0.0f);
            V3 prev = pt(x0, zl), first = pt(x0 + 60, zl);
            add(prev, first, false); prev = first;
            for (int q = 1; q <= n; ++q) { const float an = -kPi / 2 + (kPi / 2) * q / n; V3 p = pt(x0 + 60 + Rl * cosf(an), oz + R + Rl * sinf(an)); add(prev, p, true); prev = p; }
        }
        Log("railpar row %d: D %.1f R %.0f, %d arc pieces per line at z %.0f", row, D, R, n, oz);
    }
    eng::QueueInstant(jobs);
}
// test: DistrictPlanner.railbridge "x1 x2 z0 dz n" - n rail bridges over the water between x1 and x2 (a west-east crossing), one
// every dz in z, each a different way: 0 plain, 1 the other kind, 2 with 30 m straight pieces either side, 3 raised 1.5 m,
// 4 as arc, 5 a plain one again (the game's verdict is in the log: "railbridge variant")
static void RailBridgeTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.railbridge";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy()) return;
    float x1 = 0, x2 = 0, z0 = 0, dz = 40; int n = 6; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%f %f %f %f %d", &x1, &x2, &z0, &dz, &n); fclose(f); } }
    if (!DeleteFileW(fn.c_str())) return;
    std::vector<eng::InstantJob> jobs;
    auto pt = [&](float x, float z) { V3 p{ x, 0, z }; p.y = eng::TerrainHeight(x, z); return p; };
    for (int k = 0; k < n; ++k) {
        const float z = z0 + k * dz;
        float xa = x1, xb = x2;
        while (xa < xb && eng::TerrainHeight(xa + 2, z) >= kInfWater) xa += 2;   // the near bank: the last dry point
        while (xb > xa && eng::TerrainHeight(xb - 2, z) >= kInfWater) xb -= 2;   // the far bank
        const InfKind& bk = kInfRailBridges[k == 1 ? 1 : 0], &rk = kInfRails[g_infRailKind];
        eng::InstantJob b; b.kind = 1; b.mgr = 0xf908; b.type = bk.tool; b.lineType = bk.type; b.sub = bk.sub; b.a = pt(xa, z); b.b = pt(xb, z);
        if (k == 3) { b.ha = 1.5f; b.hb = 1.5f; }
        b.curve = k == 4;
        if (k == 2) {
            eng::InstantJob r; r.kind = 1; r.mgr = 0xf908; r.type = rk.tool; r.lineType = rk.type; r.sub = rk.sub; r.a = pt(xa - 30, z); r.b = b.a; jobs.push_back(r);
        }
        jobs.push_back(b);
        if (k == 2) { eng::InstantJob r; r.kind = 1; r.mgr = 0xf908; r.type = rk.tool; r.lineType = rk.type; r.sub = rk.sub; r.a = b.b; r.b = pt(xb + 30, z); jobs.push_back(r); }
        Log("railbridge variant %d: z %.0f, %.0f -> %.0f (%.0f m), banks %.1f / %.1f m", k, z, xa, xb, xb - xa, eng::TerrainHeight(xa, z), eng::TerrainHeight(xb, z));
    }
    eng::QueueInstant(jobs);
}
// test: DistrictPlanner.waterscan "x z half step" - the log gets a text map of the land (. / #: water) round x z
static void WaterScanTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.waterscan";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    float x = 0, z = 0, half = 2000, step = 50; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%f %f %f %f", &x, &z, &half, &step); fclose(f); } }
    if (!DeleteFileW(fn.c_str())) return;
    Log("waterscan %.0f %.0f half %.0f step %.0f (row = z up to down, column = x left to right)", x, z, half, step);
    for (float zz = z - half; zz <= z + half; zz += step) { std::string r; for (float xx = x - half; xx <= x + half; xx += step) r += eng::TerrainHeight(xx, zz) < 0.3f ? '#' : '.'; Log("ws %6.0f %s", zz, r.c_str()); }
}
// test: DistrictPlanner.icfree "size" - the view flies to the emptiest flat dry square of that size within 4 km (no
// buildings, no lines), so interchange tests one after another do not land on each other
static void IcFreeTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.icfree";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    float sz = 600; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%f", &sz); fclose(f); } }
    if (!DeleteFileW(fn.c_str())) return;
    V3 c{}; if (!ViewCentre(c)) return;
    std::vector<PathSeg> lines;
    for (int mo : { 0xf7a0, 0xf968, 0xf908, 0xfa18, 0xfa20, 0xfa98, 0xfaf0 }) { std::vector<std::vector<V3>> M; eng::ListNetLines(mo, M);
        for (auto& l : M) for (size_t q = 0; q + 1 < l.size(); ++q) lines.push_back({ l[q].x, l[q].z, l[q + 1].x, l[q + 1].z }); }
    float best = 1e9f, x = c.x, z = c.z;
    for (float rr = 0; rr <= 4000; rr += 250) for (int k = 0; k < (rr == 0 ? 1 : 16); ++k) {
        const float px = c.x + rr * cosf(k * kPi / 8), pz = c.z + rr * sinf(k * kPi / 8);
        int bad = 0; const float h0 = eng::TerrainHeight(px, pz); float hmin = h0, hmax = h0;
        for (float du = -sz / 2; du <= sz / 2; du += 40) for (float dv = -sz / 2; dv <= sz / 2; dv += 40) {
            const float qx = px + du, qz = pz + dv, h = eng::TerrainHeight(qx, qz);
            hmin = std::min(hmin, h); hmax = std::max(hmax, h);
            if (h < 1.0f) bad += 5;
            if (eng::Occupied(qx, qz)) bad += 3;
            for (auto& q : lines) if (SegDist(q, qx, qz) < 30) { bad += 3; break; }
        }
        const float score = bad * 10 + (hmax - hmin) + rr * 0.001f;
        if (score < best) { best = score; x = px; z = pz; }
    }
    Log("icfree: spot %.0f %.0f for %.0f m (score %.1f)", x, z, sz, best);
    ViewGoTo(x, z); g_icFreeSet = true; g_icFreeX = x; g_icFreeZ = z;
}

// test: DistrictPlanner.camup "dy" - the view raised by dy (an overall screenshot)
static void CamUpTick() {
    std::wstring fn = GameDir() + L"DistrictPlanner.camup";
    FILE* f = _wfopen(fn.c_str(), L"r"); if (!f) return;
    float dy = 300; fscanf(f, "%f", &dy); fclose(f); DeleteFileW(fn.c_str());
    eng::MoveCamera(0, dy, 0); Log("camera raised by %.0f", dy);
}
// test: DistrictPlanner.cameye "dx dy dz" - only the eye moved (a tilted view of the heights)
static void CamEyeTick() {
    std::wstring fn = GameDir() + L"DistrictPlanner.cameye";
    FILE* f = _wfopen(fn.c_str(), L"r"); if (!f) return;
    float x = 0, y = 0, z = 0; fscanf(f, "%f %f %f", &x, &y, &z); fclose(f); DeleteFileW(fn.c_str());
    eng::MoveEye(x, y, z); Log("camera eye moved by %.0f %.0f %.0f", x, y, z);
}
// test: DistrictPlanner.autoictest - a straight road along x through the view centre, then a route across it (points
// 500 m either side along z) built with "interchanges at crossings" on
static void AutoIcTest() {
    static int stage = 0; static V3 c{}; static DWORD t0 = 0; static bool s_par = false;
    std::wstring fn = GameDir() + L"DistrictPlanner.autoictest";
    if (stage == 0) {
        if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy() || !ViewCentre(c)) return;
        { FILE* f = _wfopen(fn.c_str(), L"r"); int v = 1; if (f) { fscanf(f, "%d", &v); fclose(f); } s_par = v == 2; }
        if (!DeleteFileW(fn.c_str())) return;
        std::vector<eng::InstantJob> jobs;
        for (int k = -3; k < 3; ++k) {
            eng::InstantJob j; j.kind = 1; j.type = kInfRoads[2].tool; j.lineType = kInfRoads[2].type; j.sub = kInfRoads[2].sub;
            j.a = { c.x + k * 100.0f, 0, c.z + 7 }; j.b = { c.x + (k + 1) * 100.0f, 0, c.z + 7 };
            j.a.y = eng::TerrainHeight(j.a.x, j.a.z); j.b.y = eng::TerrainHeight(j.b.x, j.b.z); jobs.push_back(j);
        }
        eng::QueueInstant(jobs); stage = 1; t0 = GetTickCount();
        Log("autoictest: the crossing road queued at %.0f %.0f", c.x, c.z);
        return;
    }
    if (stage == 1 && !eng::InstantBusy() && GetTickCount() - t0 > 3000) {
        g_infPts.clear();
        for (float dz : { -800.0f, 800.0f }) { V3 p{ c.x + 3, 0, c.z + dz }; p.y = eng::TerrainHeight(p.x, p.z); g_infPts.push_back(p); }
        g_infNet = 0; g_infOpen = true; g_infAutoIc = true;
        bool par = g_infParallel; g_infParallel = s_par;
        InfMakeRoute(true);
        Log("autoictest: route %d pieces, building with interchanges", (int)g_infRoute.size());
        if (!g_infRoute.empty()) InfBuild();
        g_infParallel = par; stage = 0;
    }
}
// RE (flag DistrictPlanner.rtdump): one 40 m piece of each road kind side by side at the view centre, to find the
// road type in the piece struct (with DistrictPlanner.piecedump "f7a0 -N" afterwards)
// test: DistrictPlanner.roadfield "build" - an asphalt road and a one-lane road at the view centre (along x, 30 m apart);
// "dump [off val]" - the fields of the road pieces within 80 m of the view centre logged (and one int set)
// test: DistrictPlanner.mgrdump "tag" - the road construction manager dumped (eng::DumpRoadMgr)
static void MgrDumpTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.mgrdump";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    char t[32] = "x"; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%31s", t); fclose(f); } }
    if (!DeleteFileW(fn.c_str())) return;
    eng::DumpRoadMgr(t);
}
// test: DistrictPlanner.arcrtest "R1 R2 ..." - at the view centre, for each radius a straight piece east 60 m and then
// an arc piece (curve) to a point 80 m east, 80 m north of its end; R 0 leaves the game's value; rows 120 m apart
static void ArcRTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.arcrtest";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy()) return;
    V3 c; if (!ViewCentre(c)) return;
    std::vector<float> rs; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { float r; while (fscanf(f, "%f", &r) == 1) rs.push_back(r); fclose(f); } }
    if (!DeleteFileW(fn.c_str())) return;
    std::vector<eng::InstantJob> jobs; const InfKind& rk = kInfRoads[2];
    for (size_t k = 0; k < rs.size(); ++k) {
        float x0 = c.x - 120 + 130.0f * k, z0 = c.z - 60;
        auto P = [&](float x, float z) { V3 p{ x, 0, z }; p.y = eng::TerrainHeight(x, z); return p; };
        eng::InstantJob s; s.kind = 1; s.type = rk.tool; s.lineType = rk.type; s.sub = rk.sub; s.a = P(x0, z0); s.b = P(x0, z0 + 60); jobs.push_back(s);
        eng::InstantJob a = s; a.a = s.b; a.b = P(x0 + 80, z0 + 140); a.curve = true; a.arcR = rs[k]; jobs.push_back(a);
    }
    eng::QueueInstant(jobs); Log("arcrtest: %zu radii at %.0f %.0f", rs.size(), c.x, c.z);
}
// test: DistrictPlanner.onepiece "x1 z1 x2 z2 [curve]" - one asphalt road piece (world coordinates)
// test: DistrictPlanner.leveltest, lines "x z height": the terrain texel nearest to (x, z) set to that height (exact), to try what the game says to a tunnel mouth
static void LevelTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.leveltest";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::LevelPending()) return;
    float ox = 0, oz = 0, step = 0; if (!eng::TerrainGrid(ox, oz, step)) return;
    std::vector<V3> lv; FILE* f = _wfopen(fn.c_str(), L"r"); if (!f) return; char ln[200]; float x, z, h;
    while (fgets(ln, sizeof(ln), f)) if (sscanf(ln, "%f %f %f", &x, &z, &h) == 3) lv.push_back({ ox + lroundf((x - ox) / step) * step, h, oz + lroundf((z - oz) / step) * step });
    fclose(f); if (!DeleteFileW(fn.c_str())) return;
    if (!lv.empty()) { eng::QueueLevel(lv, true); Log("leveltest: %zu texels", lv.size()); }
}
static void OnePieceTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.onepiece";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy()) return;
    {   // lines "x1 z1 x2 z2 h1 h2 tool type sub mgrhex [kind]" (heights over the ground): any tool on any network, all at once
        std::vector<eng::InstantJob> js; FILE* f = _wfopen(fn.c_str(), L"r"); if (!f) return; char ln[200];
        while (fgets(ln, sizeof(ln), f)) { eng::InstantJob j; j.kind = 1; char tool[40]; unsigned mgr = 0;
            int kind = 1; if (sscanf(ln, "%f %f %f %f %f %f %39s %d %d %x %d", &j.a.x, &j.a.z, &j.b.x, &j.b.z, &j.ha, &j.hb, tool, &j.lineType, &j.sub, &mgr, &kind) < 10) continue; j.kind = kind;   // (11th: 18 = only ask the game, build nothing)
            j.type = tool; j.mgr = (int)mgr; j.a.y = eng::TerrainHeight(j.a.x, j.a.z); j.b.y = eng::TerrainHeight(j.b.x, j.b.z);
            if (j.ha > 900) j.ha = j.b.y + j.hb - j.a.y; else if (j.hb > 900) j.hb = j.a.y + j.ha - j.b.y;   // (999: level with the other end)
            js.push_back(j); }
        fclose(f);
        if (!js.empty()) { if (DeleteFileW(fn.c_str())) { eng::QueueInstant(js); Log("onepiece: %zu tool lines", js.size()); } return; }
    }
    float v[4] = {}; int cv = 0; float hh[2] = { 0, 0 }; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%f %f %f %f %d %f %f", &v[0], &v[1], &v[2], &v[3], &cv, &hh[0], &hh[1]); fclose(f); } }
    if (!DeleteFileW(fn.c_str())) return;
    // (5th number: 10 * road kind + curve flag; 100 + n: bridge kind n, height 6th number)
    // (1000 + kind: any road kind, straight)
    int anyKind = -1; if (cv >= 1000) { anyKind = cv - 1000; cv = 0; }
    const bool isBr = cv >= 100; const int brK = std::clamp(cv - 100, 0, (int)INF_N(kInfBridgeKinds) - 1);
    const InfKind& rk = isBr ? kInfBridgeKinds[brK] : kInfRoads[anyKind >= 0 ? std::clamp(anyKind, 0, (int)INF_N(kInfRoads) - 1) : cv >= 10 ? std::clamp(cv / 10, 0, (int)INF_N(kInfRoads) - 1) : 2]; cv = isBr ? 0 : cv % 10;
    eng::InstantJob j; j.kind = 1; j.type = rk.tool; j.lineType = rk.type; j.sub = rk.sub; j.curve = cv != 0;
    j.a = { v[0], 0, v[1] }; j.b = { v[2], 0, v[3] }; j.a.y = eng::TerrainHeight(j.a.x, j.a.z); j.b.y = eng::TerrainHeight(j.b.x, j.b.z);
    if (anyKind == 2000) { j.kind = 3; j.mgr = 0xfa20; j.type.clear(); j.lineType = 10; j.sub = 0; j.arg = 10; j.chain = 0; j.curve = false; }     // (3000: a low voltage line)
    if (anyKind == 1000) { j.mgr = 0xf908; j.type = "rail_concrete"; j.lineType = 1; j.sub = 0; }     // (2000: one concrete track)
    if (isBr) { j.ha = hh[0]; j.hb = hh[1]; }   // (a bridge: its end heights over the ground, 6th and 7th numbers)
    {   std::string pr; char t[24]; for (int k = 0; k <= 20; ++k) { float x = v[0] + (v[2] - v[0]) * k / 20, z = v[1] + (v[3] - v[1]) * k / 20; snprintf(t, sizeof(t), " %.2f", eng::TerrainHeight(x, z)); pr += t; }
        Log("onepiece ground every 1/20:%s", pr.c_str()); }
    eng::QueueInstant({ j }); Log("onepiece %.0f %.0f -> %.0f %.0f", v[0], v[1], v[2], v[3]);
}
// test: DistrictPlanner.angletest - a road along x through the view centre, then pieces leaving its middle at 20..60 deg
// (to +z) and pieces ending on its middle at the same angles (from -z), 40 m long, 60 m apart: the smallest junction angle
static void AngleTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.angletest";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy()) return;
    V3 c; if (!ViewCentre(c)) return;
    if (!DeleteFileW(fn.c_str())) return;
    const InfKind& rk = kInfRoads[2];
    auto P = [&](float x, float z) { V3 p{ c.x + x, 0, c.z + z }; p.y = eng::TerrainHeight(p.x, p.z); return p; };
    auto J = [&](V3 a, V3 b) { eng::InstantJob j; j.kind = 1; j.type = rk.tool; j.lineType = rk.type; j.sub = rk.sub; j.a = a; j.b = b; return j; };
    std::vector<eng::InstantJob> jobs;
    const float angs[] = { 20, 25, 30, 35, 40, 45, 50, 60 };
    for (int k = 0; k < 8; ++k) { float z = -280 + 80.0f * k, a = angs[k] * kPi / 180;   // a road of its own for each angle
        jobs.push_back(J(P(-200, z), P(-80, z))); jobs.push_back(J(P(-80, z), P(80, z))); jobs.push_back(J(P(80, z), P(200, z)));   // nodes at -80 and 80
        jobs.push_back(J(P(-80, z), P(-80 + 40 * cosf(a), z + 40 * sinf(a))));              // leaving the road
        jobs.push_back(J(P(80 - 40 * cosf(a), z + 40 * sinf(a)), P(80, z))); }              // ending on the road
    eng::QueueInstant(jobs); Log("angletest at %.0f %.0f: pieces 1.. = leave/end at 20 25 30 35 40 45 50 60 deg", c.x, c.z);
}
static void RoadFieldTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.roadfield";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy()) return;
    V3 c; if (!ViewCentre(c)) return;
    char w[16] = ""; int off = -1, val = 0; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%15s %x %d", w, &off, &val); fclose(f); } }
    if (!DeleteFileW(fn.c_str())) return;
    if (std::string(w) == "build") {
        std::vector<eng::InstantJob> jobs;
        for (int n = 0; n < 4; ++n) { const InfKind& rk = kInfRoads[n == 0 ? 2 : n == 1 ? 7 : n == 2 ? 1 : 5]; eng::InstantJob j; j.kind = 1; j.type = rk.tool; j.lineType = rk.type; j.sub = rk.sub;
            j.a = { c.x - 40, 0, c.z + n * 30.0f }; j.b = { c.x + 40, 0, c.z + n * 30.0f }; j.a.y = eng::TerrainHeight(j.a.x, j.a.z); j.b.y = eng::TerrainHeight(j.b.x, j.b.z); jobs.push_back(j); }
        eng::QueueInstant(jobs); Log("roadfield: asphalt at z %.0f, one lane at z %.0f", c.z, c.z + 30);
    } else eng::RoadFields(c, 80, off, val);
}
static void RoadTypeTest() {
    static int stage = 0; static V3 c0{}; static DWORD t0 = 0;
    if (stage == 1 && !eng::InstantBusy() && GetTickCount() - t0 > 3000) {   // measure: occupied across each road
        stage = 0;
        for (int n = 0; n < 6; ++n) {
            float zc = c0.z + n * 30.0f, lo = 99, hi = -99;
            for (float d = -14; d <= 14; d += 0.25f) if (eng::Occupied(c0.x, zc + d) & 2) { lo = std::min(lo, d); hi = std::max(hi, d); }
            Log("rtdump width: road %d at z %.0f occupied %.2f .. %.2f = %.2f m", n, zc, lo, hi, hi - lo + 0.25f);
        }
    }
    std::wstring fn = GameDir() + L"DistrictPlanner.rtdump";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy()) return;
    V3 c; if (!ViewCentre(c)) return;
    if (!DeleteFileW(fn.c_str())) return;
    std::vector<eng::InstantJob> jobs; int n = 0;
    for (int k : { 1, 2, 3, 7, 8, 11 }) {
        const InfKind& rk = kInfRoads[k]; eng::InstantJob j; j.kind = 1; j.type = rk.tool; j.lineType = rk.type; j.sub = rk.sub;
        j.a = { c.x - 20, 0, c.z + n * 30.0f }; j.b = { c.x + 20, 0, c.z + n * 30.0f };
        j.a.y = eng::TerrainHeight(j.a.x, j.a.z); j.b.y = eng::TerrainHeight(j.b.x, j.b.z); jobs.push_back(j); ++n;
        Log("rtdump: %s type %d sub %d at z %.0f", rk.tool, rk.type, rk.sub, j.a.z);
    }
    eng::QueueInstant(jobs); stage = 1; c0 = c; t0 = GetTickCount();
}
// RE (flag DistrictPlanner.deltest): "b x z" - demolish the building there (job kind 15); "s x1 z1 x2 z2 type" - a strip
// of the game's area demolition tool terrain_demolish (line tool on the surface manager, like the decorative surfaces)
static void DeleteTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.deltest";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy()) return;
    char m = 0; float v[5] = {}; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, " %c %f %f %f %f %f", &m, &v[0], &v[1], &v[2], &v[3], &v[4]); fclose(f); } }
    if (!DeleteFileW(fn.c_str())) return;
    eng::InstantJob j;
    if (m == 'b') { j.kind = 15; j.a = { v[0], 0, v[1] }; }
    else if (m == 'p') {   // "p x z mgr(hex as decimal)" - one brush stroke on a line manager
        j.kind = 16; j.a = { v[0], 0, v[1] }; j.mgr = (int)v[2] ? (int)v[2] : 0xf7a0; }
    else { j.kind = 3; j.mgr = 0xf7a8; j.type = "terrain_demolish"; j.lineType = (int)v[4]; j.sub = 0; j.arg = -20;
        j.a = { v[0], 0, v[1] }; j.b = { v[2], 0, v[3] }; j.a.y = eng::TerrainHeight(j.a.x, j.a.z); j.b.y = eng::TerrainHeight(j.b.x, j.b.z); }
    Log("deltest %c %.0f %.0f %.0f %.0f type %d", m, v[0], v[1], v[2], v[3], (int)v[4]);
    eng::QueueInstant({ j });
}
// RE (flag DistrictPlanner.pardist "kind"): pairs of parallel 60 m roads of that kind (index in kInfRoads) at axis
// distances 10..18 m, 80 m apart along x - which second road does the game take (the parallel route's minimum)?
static void ParDistTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.pardist";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy()) return;
    V3 c; if (!ViewCentre(c)) return;
    int kind = 2; float ax = 0, az = 0; int gotXY = 0; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { gotXY = fscanf(f, "%d %f %f", &kind, &ax, &az); fclose(f); } }
    if (gotXY == 3) { c.x = ax + 1000; c.z = az; }      // "kind x z": the pairs start at x, z (world)
    if (!DeleteFileW(fn.c_str())) return;
    const InfKind& rk = kInfRoads[std::clamp(kind, 0, (int)(sizeof(kInfRoads) / sizeof(kInfRoads[0])) - 1)];
    std::vector<eng::InstantJob> jobs; int n = 0;
    for (float d : { 10.0f, 11.0f, 12.0f, 13.0f, 14.0f, 16.0f, 18.0f, 22.0f }) {
        for (int side = 0; side < 2; ++side) {
            eng::InstantJob j; j.kind = 1; j.type = rk.tool; j.lineType = rk.type; j.sub = rk.sub;
            float x0 = c.x - 1000 + n * 80.0f, z = c.z + side * d + (kind == 3 ? 60.0f : 0.0f);
            j.a = { x0, 0, z }; j.b = { x0 + 60, 0, z }; j.a.y = eng::TerrainHeight(j.a.x, j.a.z); j.b.y = eng::TerrainHeight(j.b.x, j.b.z);
            jobs.push_back(j);
        }
        Log("pardist: %s pair at x %.0f, axis distance %.0f m", rk.tool, c.x - 1000 + n * 80.0f, d); ++n;
    }
    eng::QueueInstant(jobs);
}
// RE (flag DistrictPlanner.pardist2 "x z"): two-piece lines with a 25 deg bend, the second line 11..18 m to the left
// (mitred at the bend), bend to the right and to the left - do parallel roads that bend at the same place stand?
static void ParBendTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.pardist2";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy()) return;
    float x0 = 0, z0 = 0; int arcs = 0; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%f %f %d", &x0, &z0, &arcs); fclose(f); } }
    if (!DeleteFileW(fn.c_str())) return;
    const InfKind& rk = kInfRoads[2]; std::vector<eng::InstantJob> jobs; int n = 0;
    if (arcs) {   // "x z 1": a straight then an arc continuing it (R 90, 40 deg), the second line concentric d to the inside / outside
        for (int side = -1; side <= 1; side += 2) for (float d : { 22.0f, 30.0f }) for (int stag = 0; stag < 2; ++stag) {
            float bx = x0 + n * 170.0f, bz = z0; ++n;
            float R = 90, th = 40 * kPi / 180;
            auto P = [&](float off, float a) {             // a <= 0: on the straight (a = -metres before the bend), a > 0: angle on the arc
                if (a <= 0) return V3{ bx + 60 + a, 0, bz + off };
                float r = R - off; return V3{ bx + 60 + sinf(a) * r, 0, bz + R - cosf(a) * r }; };
            auto add = [&](V3 a, V3 b, bool curve) { a.y = eng::TerrainHeight(a.x, a.z); b.y = eng::TerrainHeight(b.x, b.z);
                eng::InstantJob j; j.kind = 1; j.type = rk.tool; j.lineType = rk.type; j.sub = rk.sub; j.a = a; j.b = b; j.curve = curve; jobs.push_back(j); };
            const float o = side * d;
            add(P(0, -60), P(0, 0), false); add(P(0, 0), P(0, th), true);
            if (!stag) { add(P(o, -60), P(o, 0), false); add(P(o, 0), P(o, th), true); }
            else { add(P(o, -60), P(o, -25), false); add(P(o, -25), P(o, 0), false); add(P(o, 0), P(o, th / 2), true); add(P(o, th / 2), P(o, th), true); }
            Log("pardist2 arcs: second line %.0f m %s, joints %s, at x %.0f", d, side > 0 ? "inside" : "outside", stag ? "extra" : "side by side", bx);
        }
        eng::QueueInstant(jobs); return;
    }
    for (int side = -1; side <= 1; side += 2) for (float d : { 22.0f, 25.0f, 30.0f, 40.0f }) {
        float bx = x0 + n * 150.0f, bz = z0; ++n;
        float a2 = side * 25 * kPi / 180;
        V3 A0{ bx, 0, bz }, A1{ bx + 60, 0, bz }, A2{ bx + 60 + 60 * cosf(a2), 0, bz + 60 * sinf(a2) };
        float h = a2 / 2, m = d / cosf(h);                         // mitre at the bend
        V3 B0{ A0.x, 0, A0.z + d }, B1{ A1.x - sinf(h) * m, 0, A1.z + cosf(h) * m }, B2{ A2.x - sinf(a2) * d, 0, A2.z + cosf(a2) * d };
        for (auto* P : { &A0, &A1, &A2, &B0, &B1, &B2 }) P->y = eng::TerrainHeight(P->x, P->z);
        auto add = [&](V3 a, V3 b) { eng::InstantJob j; j.kind = 1; j.type = rk.tool; j.lineType = rk.type; j.sub = rk.sub; j.a = a; j.b = b; jobs.push_back(j); };
        add(A0, A1); add(A1, A2); add(B0, B1); add(B1, B2);
        Log("pardist2: bend %s, %.0f m apart, at x %.0f", side > 0 ? "left" : "right", d, bx);
    }
    eng::QueueInstant(jobs);
}
// RE (flag DistrictPlanner.rprobe: lines "x1 z1 x2 z2"): probe variants of road pieces (engine job kind 17)
static void RoadProbeTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.rprobe";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES || eng::InstantBusy()) return;
    std::vector<eng::InstantJob> jobs;
    if (FILE* f = _wfopen(fn.c_str(), L"r")) { float v[4]; int fp = 0; char w[8] = "";
        int ns = 0; if (fscanf(f, " %7[frnab]", w) == 1) { fp = w[0] == 'f'; ns = w[0] == 'n' ? 1 : w[0] == 'a' ? 2 : w[0] == 'b' ? 3 : 0; }   // a: start snapped only, b: end only   // optional first word: "f" footpaths, "r" roads, "n" roads without the snap
        while (fscanf(f, "%f %f %f %f", &v[0], &v[1], &v[2], &v[3]) == 4) { eng::InstantJob j; j.kind = 17; j.mgr = fp ? 0xf968 : 0; j.sub = ns; j.a = { v[0], 0, v[1] }; j.b = { v[2], 0, v[3] }; jobs.push_back(j); } fclose(f); }
    if (!DeleteFileW(fn.c_str())) return;
    eng::QueueInstant(jobs);
}
// RE (flag DistrictPlanner.pieceh "x z r"): every road piece within r - its curve points' height over the ground
static void PieceHeightTest() {
    std::wstring fn = GameDir() + L"DistrictPlanner.pieceh";
    if (GetFileAttributesW(fn.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    float x = 0, z = 0, r = 100; { FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { fscanf(f, "%f %f %f", &x, &z, &r); fclose(f); } }
    if (!DeleteFileW(fn.c_str())) return;
    std::vector<eng::NetPiece> P; std::vector<eng::NetNode> N; eng::ListNetPieces(0xf7a0, P, N);
    for (auto& pc : P) {
        bool closeP = false; for (auto& q : pc.pts) if (hypotf(q.x - x, q.z - z) < r) closeP = true;
        if (!closeP) continue;
        std::string s; char b[48];
        for (size_t k = 0; k < pc.pts.size(); k += std::max<size_t>(1, pc.pts.size() / 8)) { snprintf(b, sizeof(b), " %.0f,%.0f:%+.1f", pc.pts[k].x, pc.pts[k].z, pc.pts[k].y - eng::TerrainHeight(pc.pts[k].x, pc.pts[k].z)); s += b; }
        Log("pieceh kind %d:%s", pc.type, s.c_str());
    }
}
void InterchangeTick() { LevelTest(); EmbankmentTick(); PieceHeightTest(); RoadProbeTest(); ParBendTest(); ParDistTest(); DeleteTest(); RoadTypeTest(); RoadFieldTest(); OnePieceTest(); AngleTest(); MgrDumpTest(); ArcRTest(); AutoIcTest(); CamUpTick(); CamEyeTick(); if (g_icOpenReq) { g_icOpenReq = false; g_infOpen = true; g_icTabReq = true; } if (g_icCloseReq) { g_icCloseReq = false; g_icOpen = false; } OverpassTest(); WaterScanTest(); RailArcTest(); ArcChainTest(); ShapeCheckTest(); ArcOneTest(); BridgeProbeTest(); RailParTest(); RailBridgeTest(); IcFreeTest(); IcTest(); IcPicking(); }

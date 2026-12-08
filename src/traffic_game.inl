// Traffic management, game side (included in engine.cpp, inside namespace eng).
// Addresses of Steam build 26898154 / 26953348 (SizeOfImage 0xae9000), found 2026-12-08 (docs/internals.md "Трафик").
// The game has signs, junction modes and traffic lights of its own: the mod only calls what a click would call.
// Road node: +4 position, +0x10 vector of neighbour nodes, +0x28 vector of the pieces to them, +0xb8 sign object,
// +0xc0 junction ("crossroad": first int 0 no signs, 1 main roads, 2 traffic lights). Sign object: +0x1ab / +0x1ac the
// sign id for travel towards neighbour [1] / [0], +0x1b0 / +0x1b4 its value. Piece +0x1bc: one-way (0, 1, 2).
namespace trf {
static const DWORD kSignAdd = 0x43eab0, kSignChange = 0x43f3e0, kSignErase = 0x43c2e0, kCrossMode = 0x43c3e0,
                   kSplit = 0x56abb0, kPieceIdx = 0x5639d0, kMerge = 0x567cf0,
                   kSetKind = 0x545fd0, kRebuild = 0x578570;     // piece: new kind (as modernising does) / drawn again
static const DWORD kClickFlag = 0xa9ef51;     // byte the click handlers require
struct Site { DWORD rva; BYTE head[4]; };
static bool Ok() {     // the functions are still where they were: a game update must not be called blind
    static int ok = -1;
    if (ok >= 0) return ok == 1;
    ok = 0;
    if (!gx::Supported()) return false;
    auto* nt = (IMAGE_NT_HEADERS*)(gx::Base() + ((IMAGE_DOS_HEADER*)gx::Base())->e_lfanew);
    if (nt->OptionalHeader.SizeOfImage != 0xae9000) return false;
    const Site s[] = { { kSignAdd, { 0x48, 0x8b, 0xc4, 0x55 } }, { kSignErase, { 0x40, 0x53, 0x48, 0x83 } },
                       { kCrossMode, { 0x48, 0x89, 0x5c, 0x24 } } };
    for (auto& k : s) { BYTE b[4]; if (!ReadMem(gx::Base() + k.rva, b, 4) || memcmp(b, k.head, 4)) { Log("traffic: code at 0x%x is not what was expected - off", k.rva); return false; } }
    ok = 1; return true;
}
static BYTE* RoadMgr() { return *(BYTE**)(gx::Game() + gx::F(0xf7a0)); }
static bool Vec(BYTE* at, std::vector<BYTE*>& out, size_t most = 400000) {
    out.clear(); BYTE* v[2]; if (!ReadMem(at, v, 16) || !v[0] || v[1] < v[0] || (size_t)(v[1] - v[0]) / 8 > most) return false;
    out.resize((v[1] - v[0]) / 8); return out.empty() || ReadMem(v[0], out.data(), out.size() * 8);
}
static BYTE* NodeNear(const V3& p, float r) {
    std::vector<BYTE*> N; if (!Vec(RoadMgr() + 0x298, N)) return nullptr;
    BYTE* best = nullptr;
    for (BYTE* n : N) { V3 q; if (!n || !ReadMem(n + 4, &q, 12)) continue; const float d = hypotf(q.x - p.x, q.z - p.z); if (d < r) { r = d; best = n; } }
    return best;
}
static bool SplitCall(BYTE* piece, int at) {
    __try {
        BYTE* m = RoadMgr();
        const int idx = ((int (*)(BYTE*, BYTE*))(gx::Base() + kPieceIdx))(m, piece);
        if (idx < 0) return false;
        ((void (*)(BYTE*, int, int, int))(gx::Base() + kSplit))(m, idx, at, 0);
        if (!piece[0x140]) ((void (*)(BYTE*, BYTE*, int))(gx::Base() + kMerge))(m, piece, -1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("traffic: split faulted"); return false; }
}
// a node at p: the one standing within 4 m, else the road piece under p is cut there (as the game's sign tool does)
static BYTE* NodeAt(const V3& p) {
    if (BYTE* n = NodeNear(p, 4)) return n;
    std::vector<BYTE*> P; if (!Vec(RoadMgr() + 0x2b0, P)) return nullptr;
    BYTE* best = nullptr; int at = -1; float bd = 8;
    for (BYTE* e : P) {
        BYTE* v[2]; if (!e || !ReadMem(e + 8, v, 16) || !v[0]) continue;
        const int n = (int)((v[1] - v[0]) / 0x18); if (n < 5 || n > 4096) continue;
        for (int k = 2; k < n - 2; ++k) { V3 q; if (!ReadMem(v[0] + (size_t)k * 0x18, &q, 12)) break; const float d = hypotf(q.x - p.x, q.z - p.z); if (d < bd) { bd = d; best = e; at = k; } }
    }
    if (!best || !SplitCall(best, at)) return nullptr;
    std::vector<BYTE*> N; if (!Vec(RoadMgr() + 0x298, N) || N.empty()) return nullptr;
    V3 q{}; ReadMem(N.back() + 4, &q, 12);
    return hypotf(q.x - p.x, q.z - p.z) < 10 ? N.back() : nullptr;
}
static BYTE* PieceNearest(const V3& p, float most) {
    std::vector<BYTE*> P; if (!Vec(RoadMgr() + 0x2b0, P)) return nullptr;
    BYTE* best = nullptr;
    for (BYTE* e : P) {
        BYTE* v[2]; if (!e || !ReadMem(e + 8, v, 16) || !v[0]) continue;
        const int cnt = (int)((v[1] - v[0]) / 0x18); if (cnt < 2 || cnt > 4096) continue;
        for (int k = 0; k + 1 < cnt; ++k) {
            V3 a, b; if (!ReadMem(v[0] + (size_t)k * 0x18, &a, 12) || !ReadMem(v[0] + (size_t)(k + 1) * 0x18, &b, 12)) break;
            const float dx = b.x - a.x, dz = b.z - a.z, l2 = std::max(0.01f, dx * dx + dz * dz), t = std::clamp(((p.x - a.x) * dx + (p.z - a.z) * dz) / l2, 0.0f, 1.0f);
            const float d = hypotf(p.x - a.x - dx * t, p.z - a.z - dz * t);
            if (d < most) { most = d; best = e; }
        }
    }
    return best;
}
// the pieces of the street through `first`, up to the next junction both ways
static std::vector<BYTE*> Street(BYTE* first) {
    std::vector<BYTE*> out{ first };
    for (int end = 0; end < 2; ++end) {
        BYTE* piece = first; BYTE* node = nullptr; ReadMem(first + (end ? 0x28 : 0x20), &node, 8);
        for (int k = 0; node && k < 200; ++k) {
            std::vector<BYTE*> pc; if (!Vec(node + 0x28, pc, 64) || pc.size() != 2) break;
            BYTE* next = pc[0] == piece ? pc[1] : pc[0]; if (std::find(out.begin(), out.end(), next) != out.end()) break;
            BYTE* nd[2] = {}; if (!ReadMem(next + 0x20, nd, 16)) break;
            out.push_back(next); piece = next; node = nd[nd[0] == node ? 1 : 0];
        }
    }
    return out;
}
static bool KindCall(BYTE* piece, int type, int sub) {
    __try {
        if (piece[0x141]) ((void (*)(BYTE*, BYTE*, int, int, int))(gx::Base() + kSetKind))(RoadMgr(), piece, type, sub, -1);
        else {      // planned, not built yet: the game will not modernise it - its kind is set and it is drawn again
            *(int*)(piece + 0x120) = type; *(int*)(piece + 0x124) = sub;
            ((void (*)(BYTE*, BYTE*, int, unsigned char, UINT64))(gx::Base() + kRebuild))(RoadMgr(), piece, 0, 1, 0);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("traffic: kind change faulted"); return false; }
}
// the lamp posts and wire poles stand on one side of the piece's own direction: turned round, they change sides
static bool FlipCall(BYTE* piece) {
    __try {
        float* p0 = *(float**)(piece + 8); float* p1 = *(float**)(piece + 0x10);
        const int n = (int)((BYTE*)p1 - (BYTE*)p0) / 0x18; if (n < 2 || n > 4096) return false;
        const float total = p0[5] + p0[(n - 1) * 6 + 5];       // point: position, two flags, distance along
        for (int i = 0, j = n - 1; i < j; ++i, --j) for (int k = 0; k < 6; ++k) std::swap(p0[i * 6 + k], p0[j * 6 + k]);
        for (int i = 0; i < n; ++i) p0[i * 6 + 5] = total - p0[i * 6 + 5];
        std::swap(*(BYTE**)(piece + 0x20), *(BYTE**)(piece + 0x28));
        int& ow = *(int*)(piece + 0x1bc); if (ow == 1 || ow == 2) ow = 3 - ow;
        ((void (*)(BYTE*, BYTE*, int, unsigned char, UINT64))(gx::Base() + kRebuild))(RoadMgr(), piece, 0, 1, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("traffic: flip faulted"); return false; }
}
static void Upgrade(const V3& at, int type, int sub, bool flip) {
    BYTE* e = PieceNearest(at, 8); if (!e) { Log("traffic: no road at %.0f %.0f", at.x, at.z); return; }
    int done = 0, left = 0;
    for (BYTE* p : Street(e)) {
        int t = 0, u = 0; ReadMem(p + 0x120, &t, 4); ReadMem(p + 0x124, &u, 4);
        if (t >= 8 || t < -1) { ++left; continue; }      // one-lane roads, bridges and tunnels keep their kind
        if (!flip && t == type && u == sub) continue;
        done += flip ? FlipCall(p) : KindCall(p, type, sub);
    }
    Log("traffic: street at %.0f %.0f - %d pieces %s, %d left as they are", at.x, at.z, done, flip ? "turned round" : "upgraded", left);
}
static void Dump(const V3& c, float r) {
    std::vector<BYTE*> N; if (!Vec(RoadMgr() + 0x298, N)) return;
    int shown = 0;
    for (BYTE* n : N) {
        V3 q; if (!n || !ReadMem(n + 4, &q, 12) || hypotf(q.x - c.x, q.z - c.z) > r) continue;
        { std::vector<BYTE*> k; BYTE* sg = nullptr; ReadMem(n + 0xb8, &sg, 8); if (r > 200 && (!Vec(n + 0x10, k, 64) || (k.size() < 3 && !sg))) continue; }    // wide: junctions and signs only
        if (shown++ > 40) continue;
        std::vector<BYTE*> nb, pc; Vec(n + 0x10, nb, 64); Vec(n + 0x28, pc, 64);
        BYTE* sign = nullptr; BYTE* cross = nullptr; ReadMem(n + 0xb8, &sign, 8); ReadMem(n + 0xc0, &cross, 8);
        char s[200] = ""; if (sign) { BYTE t[2]{}; int v[2]{}, kind = 0; ReadMem(sign + 0x1ab, t, 2); ReadMem(sign + 0x1b0, v, 8); ReadMem(sign + 0x14, &kind, 4);
            snprintf(s, sizeof(s), " sign kind %d [%d/%d] val %d/%d", kind, t[0], t[1], v[0], v[1]); }
        int mode = -1; if (cross) ReadMem(cross, &mode, 4);
        Log("trdump node %p %.1f %.1f: %d neighbours, %d pieces, cross %d%s", n, q.x, q.z, (int)nb.size(), (int)pc.size(), mode, s);
    }
    Log("trdump: %d nodes within %.0f m (of %d)", shown, r, (int)N.size());
    std::vector<BYTE*> P; if (r > 200 || !Vec(RoadMgr() + 0x2b0, P)) return;
    int pn = 0;
    for (BYTE* e : P) {
        BYTE* nd[2] = {}; V3 a{}, b{}; if (!e || !ReadMem(e + 0x20, nd, 16) || !nd[0] || !nd[1] || !ReadMem(nd[0] + 4, &a, 12) || !ReadMem(nd[1] + 4, &b, 12)) continue;
        if (hypotf((a.x + b.x) / 2 - c.x, (a.z + b.z) / 2 - c.z) > r || pn++ > 30) continue;
        int f[6] = {}; float v = 0; ReadMem(e + 0x120, f, 16); ReadMem(e + 0x1bc, &f[4], 4); ReadMem(e + 0x108, &v, 4);
        BYTE done = 0; ReadMem(e + 0x141, &done, 1); BYTE* site = nullptr; ReadMem(e + 0x138, &site, 8);
        Log("trdump piece %p %.0f %.0f -> %.0f %.0f: type %d sub %d +128 %d +12c %d oneway %d speed %.0f finished %d site %p", e, a.x, a.z, b.x, b.z, f[0], f[1], f[2], f[3], f[4], v, done, site);
    }
}
// the handlers read what the mouse is over from the game state: set it, call, put it back
static void Click(BYTE* node, BYTE* piece, DWORD fn, int arg) {
    BYTE* G = gx::Game(); BYTE* flag = gx::Base() + kClickFlag;
    BYTE* oNode = *(BYTE**)(G + 0xf6f0); BYTE* oPiece = *(BYTE**)(G + 0xf6e8);
    const BYTE o9 = G[0xfe9], oc = G[0xfec], oe = G[0xfee], o3 = G[0xff3], of = *flag;
    *(BYTE**)(G + 0xf6f0) = node; *(BYTE**)(G + 0xf6e8) = piece; G[0xfe9] = 1; G[0xfec] = G[0xfee] = G[0xff3] = 0; *flag = 1;
    __try { ((void (*)(BYTE*, int))(gx::Base() + fn))(G, arg); } __except (EXCEPTION_EXECUTE_HANDLER) { Log("traffic: call 0x%x faulted", fn); }
    *(BYTE**)(G + 0xf6f0) = oNode; *(BYTE**)(G + 0xf6e8) = oPiece; G[0xfe9] = o9; G[0xfec] = oc; G[0xfee] = oe; G[0xff3] = o3; *flag = of;
}
static bool SignCall(BYTE* node, unsigned char side, int id, int value, bool has) {
    __try {
        if (!has) ((void (*)(BYTE*, BYTE*, unsigned char, int, int))(gx::Base() + kSignAdd))(gx::Game(), node, side, id, value);
        else ((bool (*)(BYTE*, BYTE*, unsigned char, int, int))(gx::Base() + kSignChange))(gx::Game(), node, side, id, value);
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("traffic: sign call faulted"); return false; }
    return true;
}
// a sign for travel from `node` towards neighbour `next`
static bool Sign(BYTE* node, BYTE* next, int id, int value) {
    std::vector<BYTE*> nb; if (!Vec(node + 0x10, nb, 64) || nb.size() != 2) return false;
    BYTE* sign = nullptr; ReadMem(node + 0xb8, &sign, 8);
    return SignCall(node, next == nb[0] ? 1 : 0, id, value, sign != nullptr);
}

// ---- turn restrictions ----------------------------------------------------------------------------------------------
// The game has none of its own. Its path finder (0x5a40b0) asks a cost function for every step - record {parent, node,
// piece} - and takes -1 as "not this way". Both road cost functions are wrapped: a step "from road A, through this
// junction, onto road B" listed here costs -1. A ban is kept as the junction's position and the compass angles of the
// two roads at it (cutting a road does not move them), in DistrictPlanner.traffic.txt.
static SRWLOCK g_banLock = SRWLOCK_INIT;
static std::vector<TurnBan> g_bans;
static std::atomic<int> g_banN{ 0 };
static volatile LONG g_banHits = 0, g_steps = 0;

// compass angle (0..359) of the road leaving `node` along `piece`, a few metres out (a curve's own start direction)
static int PieceDeg(BYTE* node, BYTE* piece) {
    V3 n; BYTE* v[2]; if (!ReadMem(node + 4, &n, 12) || !ReadMem(piece + 8, v, 16) || !v[0]) return -1;
    const int cnt = (int)((v[1] - v[0]) / 0x18); if (cnt < 2 || cnt > 4096) return -1;
    V3 a, b; if (!ReadMem(v[0], &a, 12) || !ReadMem(v[0] + (size_t)(cnt - 1) * 0x18, &b, 12)) return -1;
    const bool fromStart = hypotf(a.x - n.x, a.z - n.z) <= hypotf(b.x - n.x, b.z - n.z);
    V3 q = fromStart ? b : a;
    for (int k = 1; k < cnt; ++k) { V3 p; if (!ReadMem(v[0] + (size_t)(fromStart ? k : cnt - 1 - k) * 0x18, &p, 12)) return -1; if (hypotf(p.x - n.x, p.z - n.z) >= 8) { q = p; break; } }
    const int d = (int)lroundf(atan2f(q.z - n.z, q.x - n.x) * 57.29578f);
    return (d + 360) % 360;
}
static bool DegNear(int a, int b) { int d = abs(a - b) % 360; if (d > 180) d = 360 - d; return d <= 20; }
// how: the search settings; byte +3 = searching backwards from the destination (travel runs child -> node -> parent)
static bool BannedStep(BYTE* record, const BYTE* how) {
    int vehicle = 0; ReadMem(how + 0x24, &vehicle, 4);
    BYTE* parent = nullptr; BYTE* node = nullptr; BYTE* in = nullptr; BYTE* out = nullptr;
    if (!ReadMem(record, &parent, 8) || !parent || !ReadMem(parent + 8, &node, 8) || !node || !ReadMem(parent + 0x10, &in, 8) || !in || !ReadMem(record + 0x10, &out, 8) || !out) return false;
    V3 n; if (!ReadMem(node + 4, &n, 12)) return false;
    BYTE back = 0; ReadMem(how + 3, &back, 1);
    if (back) std::swap(in, out);
    bool no = false;
    AcquireSRWLockShared(&g_banLock);
    for (auto& b : g_bans) {
        if (fabsf(b.x - n.x) >= 2 || fabsf(b.z - n.z) >= 2 || (b.who && !(vehicle & b.who))) continue;
        if (DegNear(b.from, PieceDeg(node, in)) && DegNear(b.to, PieceDeg(node, out))) { no = true; break; }
    }
    ReleaseSRWLockShared(&g_banLock);
    return no;
}
// ---- trains on tram roads --------------------------------------------------------------------------------------------
// The game lets only trams cross a tram/rail gate (building type 300). A railway search (settings +0xbc == 1) is let
// through it too, and on the road network keeps to roads with tram rails (type 4). A gate's connections: two tracks
// (one only in: flag +4, one only out: flag +5) and the road end, which has no piece of its own (+0x20).
static bool NoRails(const BYTE* record, const BYTE* how) {
    int net = 0, road = 1, type = 4; BYTE* p = nullptr;
    return ReadMem(how + 0xbc, &net, 4) && net == 1 && ReadMem(record + 0x10, &p, 8) && p && ReadMem(p + 0x12c, &road, 4) && road == 0
        && ReadMem(p + 0x120, &type, 4) && type != 4;
}
typedef BYTE* (*Hop_t)(BYTE*, BYTE*, int);     // the search record on the far side of a building at the record's node, or null
static Hop_t g_hop = nullptr;
static BYTE* GateStep(BYTE* record, int i) {
    __try {
        BYTE* node = *(BYTE**)(record + 8); BYTE* b = (*(BYTE***)(node + 0x70))[i];
        BYTE* kind = *(BYTE**)(b + 0x318); if (!kind || *(int*)(kind + 0x368) != 300) return nullptr;
        const int own = (*(int**)(node + 0x88))[i], other = (*(int**)(node + 0xa0))[i]; if (own < 0 || other < 0) return nullptr;
        BYTE* c = *(BYTE**)(b + 0xa10); BYTE* from = c + own * 0x60; BYTE* to = c + other * 0x60;
        if (!from[4] || !to[5]) return nullptr;
        BYTE* piece = *(BYTE**)(from + 0x20); if (!piece) piece = *(BYTE**)(to + 0x20);
        BYTE* target = *(BYTE**)(to + 0x30); if (!piece || !target) return nullptr;
        BYTE* r = (BYTE*)((void* (*)(size_t))(gx::Base() + 0x890c14))(0x40);     // the game's new: the search frees it
        memcpy(r, record, 0x40);
        *(BYTE**)r = record; *(BYTE**)(r + 8) = target; *(BYTE**)(r + 0x10) = piece; ++*(int*)(r + 0x38);
        return r;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static BYTE* HopHook(BYTE* how, BYTE* record, int i) {
    BYTE* out = g_hop(how, record, i);
    return out || *(int*)(how + 0xbc) != 1 || how[3] ? out : GateStep(record, i);     // +3: a search run backwards
}
typedef float (*Cost_t)(void*, BYTE*, void*);
static Cost_t g_cost1 = nullptr, g_cost2 = nullptr;
static float CostHook1(void* s, BYTE* record, void* r8) {
    InterlockedIncrement(&g_steps);
    if (NoRails(record, (const BYTE*)s)) return -1.0f;
    if (g_banN.load(std::memory_order_relaxed) && BannedStep(record, (const BYTE*)s)) { InterlockedIncrement(&g_banHits); return -1.0f; }
    return g_cost1(s, record, r8);
}
static float CostHook2(void* s, BYTE* record, void* r8) {
    InterlockedIncrement(&g_steps);
    if (NoRails(record, (const BYTE*)s)) return -1.0f;
    if (g_banN.load(std::memory_order_relaxed) && BannedStep(record, (const BYTE*)s)) { InterlockedIncrement(&g_banHits); return -1.0f; }
    return g_cost2(s, record, r8);
}
static bool InstallFilter() {
    static int done = -1;
    if (done >= 0) return done == 1;
    done = 0;
    const BYTE h1[8] = { 0x40, 0x53, 0x56, 0x57, 0x41, 0x55, 0x48, 0x81 }, h2[8] = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74 };
    if (!Ok() || memcmp(gx::Base() + 0x59f970, h1, 8) || memcmp(gx::Base() + 0x5a0500, h2, 8)) { Log("traffic: the path finder is not what was expected - no turn restrictions"); return false; }
    g_cost1 = (Cost_t)gx::Detour(0x59f970, 17, (void*)&CostHook1);
    g_cost2 = (Cost_t)gx::Detour(0x5a0500, 15, (void*)&CostHook2);
    done = g_cost1 && g_cost2;
    const BYTE h3[8] = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c };
    if (done && !memcmp(gx::Base() + 0x5a6b60, h3, 8)) g_hop = (Hop_t)gx::Detour(0x5a6b60, 15, (void*)&HopHook);
    Log("traffic: turn restrictions in the path finder %s, trains through tram gates %s", done ? "installed" : "FAILED", g_hop ? "on" : "off");
    return done == 1;
}
// test: the game's path finder from one building to another, as its own code calls it (0x138d10..0x138df8)
static bool Solve(BYTE* a, BYTE* b, void* out, int vehicle, float mass, int trailer) {
    static BYTE obj[0x2000];
    __try {
        ((void (*)(void*))(gx::Base() + 0x1051c0))(obj);
        *(UINT64*)(obj + 0xb8) = 2; obj[0xa] = 1; obj[5] = 1; *(float*)(obj + 0x40) = 100; obj[0xd] = 1;
        if (vehicle) { obj[0xc] = 1; *(int*)(obj + 0x24) = vehicle; *(float*)(obj + 0x38) = mass; obj[0x15] = (BYTE)trailer; }
        auto add = (void (*)(void*, void*, float, unsigned char, float))(gx::Base() + 0x5aa0a0);
        add(obj, a, 0, 1, -1); add(obj, b, 0, 1, -1);
        ((void (*)(void*))(gx::Base() + 0x5a8900))(obj);
        ((void (*)(void*, void*))(gx::Base() + 0x5ab660))(obj, out);
        ((void (*)(void*))(gx::Base() + 0x105300))(obj);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("trroute: the path finder faulted"); return false; }
}
static BYTE* RoadEnd(const V3& at) {     // what the road connection of the building at `at` is attached to
    const int n = gx::NearBuildings(at, 25);
    for (int q = 0; q < n; ++q) {
        BYTE* c[2]; if (!ReadMem(gx::g_near[q] + 0xa10, c, 16)) continue;
        for (BYTE* k = c[0]; k && k < c[1]; k += gx::CS()) { int kind = 1; BYTE* att = nullptr; ReadMem(k, &kind, 4); ReadMem(k + 0x30, &att, 8); if (kind == 0 && att) return att; }
    }
    return nullptr;
}
static void RouteTest(const V3& from, const V3& to, int vehicle, float mass, int trailer) {
    BYTE* a = RoadEnd(from); BYTE* b = RoadEnd(to);
    if (!a || !b) { Log("trroute: no road connection %s", a ? "at the end" : "at the start"); return; }
    struct Raw { BYTE** v0; BYTE** v1; BYTE** v2; } out{};      // filled with the game's memory
    const LONG steps = g_steps, hits = g_banHits;
    if (!Solve(a, b, &out, vehicle, mass, trailer)) return;
    std::string path; char t[64];
    for (BYTE** it = out.v0; it && it < out.v1; ++it) {
        BYTE* nd[2] = {}; V3 p{}, q{}; if (!ReadMem(*it + 0x20, nd, 16) || !nd[0] || !nd[1]) continue;
        ReadMem(nd[0] + 4, &p, 12); ReadMem(nd[1] + 4, &q, 12); snprintf(t, sizeof(t), " [%.0f %.0f|%.0f %.0f]", p.x, p.z, q.x, q.z); path += t;
    }
    Log("trroute vehicle %x mass %.0f trailer %d: %d pieces, %ld steps asked, %ld refused:%s", vehicle, mass, trailer, (int)(out.v1 - out.v0), g_steps - steps, g_banHits - hits, path.c_str());
}

static void SaveBans() {
    FILE* f = _wfopen((GameDir() + L"DistrictPlanner.traffic.txt").c_str(), L"w"); if (!f) return;
    for (auto& b : g_bans) fprintf(f, "%d %d %d %d %d\n", (int)lroundf(b.x), (int)lroundf(b.z), b.from, b.to, b.who);
    fclose(f);
}
static void LoadBans() {
    static bool done = false; if (done) return; done = true;
    FILE* f = _wfopen((GameDir() + L"DistrictPlanner.traffic.txt").c_str(), L"r"); if (!f) return;
    char line[96]; while (fgets(line, sizeof(line), f)) { int x, z, a, b, w = 0; if (sscanf(line, "%d %d %d %d %d", &x, &z, &a, &b, &w) >= 4) g_bans.push_back({ (float)x, (float)z, a, b, w }); }
    fclose(f); g_banN = (int)g_bans.size();
}

static std::mutex g_cmdMx;
static std::vector<TrCmd> g_cmds;
static void Run() {       // the queued changes, on the game's update thread
    std::vector<TrCmd> todo;
    { std::lock_guard<std::mutex> l(g_cmdMx); todo.swap(g_cmds); }
    for (auto& c : todo) {
        if (c.kind == 0) {          // a sign at c.p for travel towards c.q (both: and the other way)
            BYTE* n = NodeAt(c.p); std::vector<BYTE*> nb;
            if (!n || !Vec(n + 0x10, nb, 64) || nb.size() != 2) { Log("traffic: no place for a sign at %.0f %.0f", c.p.x, c.p.z); continue; }
            V3 here, a, b; if (!ReadMem(n + 4, &here, 12) || !ReadMem(nb[0] + 4, &a, 12) || !ReadMem(nb[1] + 4, &b, 12)) continue;
            const float tx = c.q.x - here.x, tz = c.q.z - here.z;
            BYTE* next = (a.x - here.x) * tx + (a.z - here.z) * tz > (b.x - here.x) * tx + (b.z - here.z) * tz ? nb[0] : nb[1];
            Sign(n, next, c.a, c.b);
            if (c.both) Sign(n, next == nb[0] ? nb[1] : nb[0], c.a, c.b);
        } else if (c.kind == 1) {   // the sign at c.p off
            BYTE* n = NodeNear(c.p, 4); BYTE* sign = nullptr;
            if (n && ReadMem(n + 0xb8, &sign, 8) && sign) Click(n, nullptr, kSignErase, 0);
        } else if (c.kind == 4 || c.kind == 5) {
            Upgrade(c.p, c.a, c.b, c.kind == 5);
        } else if (c.kind == 2) {   // junction mode c.a
            BYTE* n = NodeNear(c.p, 3); BYTE* cross = nullptr;
            if (n && ReadMem(n + 0xc0, &cross, 8) && cross) Click(n, nullptr, kCrossMode, c.a);
        } else if (c.kind == 3) {   // one-way of the road piece under c.p: c.a 0 none, 1 towards c.q, 2 away from it
            std::vector<BYTE*> P; if (!Vec(RoadMgr() + 0x2b0, P)) continue;
            BYTE* best = nullptr; float bd = 8; V3 A{}, B{};
            for (BYTE* e : P) {
                BYTE* v[2]; if (!e || !ReadMem(e + 8, v, 16) || !v[0]) continue;
                const int cnt = (int)((v[1] - v[0]) / 0x18); if (cnt < 2 || cnt > 4096) continue;
                for (int k = 0; k < cnt; ++k) { V3 q; if (!ReadMem(v[0] + (size_t)k * 0x18, &q, 12)) break; const float d = hypotf(q.x - c.p.x, q.z - c.p.z);
                    if (d < bd) { bd = d; best = e; ReadMem(v[0], &A, 12); ReadMem(v[0] + (size_t)(cnt - 1) * 0x18, &B, 12); } }
            }
            if (!best) continue;
            const bool forward = (B.x - A.x) * (c.q.x - c.p.x) + (B.z - A.z) * (c.q.z - c.p.z) >= 0;
            const int val = c.a == 0 ? 0 : (c.a == 1) == forward ? 1 : 2;     // 1: start node -> end node
            *(int*)(best + 0x1bc) = val;
            // and the rest of the street, both ways, up to the next junction
            for (int end = 0; end < 2; ++end) {
                BYTE* piece = best; BYTE* node = nullptr; ReadMem(best + (end ? 0x28 : 0x20), &node, 8);
                for (int k = 0; node && k < 200; ++k) {
                    std::vector<BYTE*> pc; if (!Vec(node + 0x28, pc, 64) || pc.size() != 2) break;
                    BYTE* next = pc[0] == piece ? pc[1] : pc[0]; if (next == best) break;
                    BYTE* nd[2] = {}; if (!ReadMem(next + 0x20, nd, 16)) break;
                    const bool entersAtStart = nd[0] == node;     // walking away from `best`
                    // travel along the street: out of best's end (end 1) when val is 1; keep that sense in `next`
                    const bool away = (val == 1) == (end == 1);
                    *(int*)(next + 0x1bc) = !val ? 0 : (away == entersAtStart) ? 1 : 2;
                    piece = next; node = nd[entersAtStart ? 1 : 0];
                }
            }
        }
    }
}

static void Tick() {     // test: DistrictPlanner.trdump "x z r"; .trsign "x z tox toz id value"; .trcross "x z mode"
    if (!Ok()) return;
    LoadBans(); InstallFilter();
    Run();
    if (DeleteFileW((GameDir() + L"DistrictPlanner.trcount").c_str())) { InstallFilter(); Log("trcount: steps asked %ld, refused %ld, bans %d", g_steps, g_banHits, (int)g_banN); }
    {   std::wstring fn = GameDir() + L"DistrictPlanner.trban";        // test: "x z from to 0|1"
        FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { float x, z; int a, b, on, who = 0; const bool got = fscanf(f, "%f %f %d %d %d %i", &x, &z, &a, &b, &on, &who) >= 5; fclose(f);
            if (DeleteFileW(fn.c_str()) && got) { TurnSet({ x, z, a, b, who }, on != 0); Log("trcount: ban %.0f %.0f %d -> %d: %d, now %d bans", x, z, a, b, on, (int)g_banN); } } }
    {   std::wstring fn = GameDir() + L"DistrictPlanner.trroute";      // test: "x z x2 z2" - the buildings there
        FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { V3 p{}, q{}; int veh = 0, trailer = 0; float mass = 0; const bool got = fscanf(f, "%f %f %f %f %i %f %d", &p.x, &p.z, &q.x, &q.z, &veh, &mass, &trailer) >= 4; fclose(f);
            if (DeleteFileW(fn.c_str()) && got) { InstallFilter(); RouteTest(p, q, veh, mass, trailer); } } }
    {   std::wstring fn = GameDir() + L"DistrictPlanner.trpts";      // test: "x z" - the first points of the piece there
        FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { V3 p{}; const bool got = fscanf(f, "%f %f", &p.x, &p.z) == 2; fclose(f);
            if (DeleteFileW(fn.c_str()) && got) if (BYTE* e = PieceNearest(p, 8)) { BYTE* v[2]; ReadMem(e + 8, v, 16); const int cnt = (int)((v[1] - v[0]) / 0x18);
                for (int k = 0; k < cnt && k < 4; ++k) { float q[6]; ReadMem(v[0] + (size_t)k * 0x18, q, 24); Log("trpts %d/%d: %.2f %.2f %.2f | %.3f %.3f %.3f", k, cnt, q[0], q[1], q[2], q[3], q[4], q[5]); } } } }
    {   std::wstring fn = GameDir() + L"DistrictPlanner.trkind";      // test: "x z type sub" (type -9: turn round)
        FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { V3 p{}; int t = 0, u = 0; const bool got = fscanf(f, "%f %f %d %d", &p.x, &p.z, &t, &u) == 4; fclose(f);
            if (DeleteFileW(fn.c_str()) && got) {
                if (t >= 100) { t -= 100; if (BYTE* e = PieceNearest(p, 8)) for (BYTE* q : Street(e)) q[0x141] = 0; }   // (100+: as a planned road)
                Upgrade(p, t, u, t == -9); } } }
    {   std::wstring fn = GameDir() + L"DistrictPlanner.trerase";      // test: "x z" - the sign there off
        FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { V3 p{}; const bool got = fscanf(f, "%f %f", &p.x, &p.z) == 2; fclose(f);
            if (DeleteFileW(fn.c_str()) && got) { TrafficQueue({ 1, p, p }); Log("trerase %.0f %.0f", p.x, p.z); } } }
    {   std::wstring fn = GameDir() + L"DistrictPlanner.troneway";     // test: "x z tox toz value"
        FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { V3 p{}, q{}; int v = 0; const bool got = fscanf(f, "%f %f %f %f %d", &p.x, &p.z, &q.x, &q.z, &v) == 5; fclose(f);
            if (DeleteFileW(fn.c_str()) && got) TrafficQueue({ 3, p, q, v }); } }
    auto flag = [](const wchar_t* name, char* buf, int n) { std::wstring fn = GameDir() + name; FILE* f = _wfopen(fn.c_str(), L"r"); if (!f) return false;
        const bool got = fgets(buf, n, f) != nullptr; fclose(f); return got && DeleteFileW(fn.c_str()); };
    char b[160]; float x, z, a, c; int i, v;
    if (flag(L"DistrictPlanner.trdump", b, sizeof(b)) && sscanf(b, "%f %f %f", &x, &z, &a) == 3) Dump({ x, 0, z }, a);
    if (flag(L"DistrictPlanner.trsign", b, sizeof(b)) && sscanf(b, "%f %f %f %f %d %d", &x, &z, &a, &c, &i, &v) == 6) {
        BYTE* n = NodeAt({ x, 0, z }); BYTE* m = NodeNear({ a, 0, c }, 3);
        Log("trsign %p -> %p id %d value %d: %d", n, m, i, v, n && m ? (int)Sign(n, m, i, v) : -1); Dump({ x, 0, z }, 8);
    }
    if (flag(L"DistrictPlanner.trcross", b, sizeof(b)) && sscanf(b, "%f %f %d", &x, &z, &i) == 3) {
        BYTE* n = NodeNear({ x, 0, z }, 3); Log("trcross node %p mode %d", n, i);
        if (n) Click(n, nullptr, kCrossMode, i);
        Dump({ x, 0, z }, 3);
    }
}
}   // namespace trf

bool TrafficOk() { return trf::Ok(); }
// the game's own open windows (G+0xcb60, as the junction editor reads it)
int GameWindows() {
    BYTE* v[2]; if (!trf::Ok() || !ReadMem(gx::Game() + 0xcb60, v, 16) || v[1] < v[0]) return 0;
    return (int)((v[1] - v[0]) / 8);
}
void TrafficQueue(const TrCmd& c) { std::lock_guard<std::mutex> l(trf::g_cmdMx); trf::g_cmds.push_back(c); }
void TurnList(std::vector<TurnBan>& out) { trf::LoadBans(); AcquireSRWLockShared(&trf::g_banLock); out = trf::g_bans; ReleaseSRWLockShared(&trf::g_banLock); }
void TurnSet(const TurnBan& b, bool banned) {
    trf::LoadBans();
    AcquireSRWLockExclusive(&trf::g_banLock);
    auto& v = trf::g_bans;
    v.erase(std::remove_if(v.begin(), v.end(), [&](const TurnBan& o) { return o.who == b.who && fabsf(o.x - b.x) < 2 && fabsf(o.z - b.z) < 2 && trf::DegNear(o.from, b.from) && trf::DegNear(o.to, b.to); }), v.end());
    if (banned) v.push_back(b);
    trf::g_banN = (int)v.size(); trf::SaveBans();
    ReleaseSRWLockExclusive(&trf::g_banLock);
}
int TurnRefused() { return (int)trf::g_banHits; }
void TrafficList(const V3& c, float r, std::vector<TrNode>& out) {
    out.clear(); if (!trf::Ok()) return;
    std::vector<BYTE*> N; if (!trf::Vec(trf::RoadMgr() + 0x298, N)) return;
    for (BYTE* n : N) {
        TrNode t{}; if (!n || !ReadMem(n + 4, &t.p, 12) || fabsf(t.p.x - c.x) > r || fabsf(t.p.z - c.z) > r) continue;
        std::vector<BYTE*> nb, pc; if (!trf::Vec(n + 0x10, nb, 64) || !trf::Vec(n + 0x28, pc, 64) || nb.size() != pc.size()) continue;
        BYTE* sign = nullptr; BYTE* cross = nullptr; ReadMem(n + 0xb8, &sign, 8); ReadMem(n + 0xc0, &cross, 8);
        t.cross = -1; if (cross) ReadMem(cross, &t.cross, 4);
        if (nb.size() < 3 && !sign) continue;       // only junctions and signs are of interest
        BYTE st[2]{}; int sv[2]{}; if (sign) { ReadMem(sign + 0x1ab, st, 2); ReadMem(sign + 0x1b0, sv, 8); }
        for (size_t i = 0; i < nb.size(); ++i) {
            TrRoad rd{}; rd.deg = trf::PieceDeg(n, pc[i]); if (rd.deg < 0) continue;
            ReadMem(nb[i] + 4, &rd.to, 12);
            int ow = 0; ReadMem(pc[i] + 0x1bc, &ow, 4); BYTE* start = nullptr; ReadMem(pc[i] + 0x20, &start, 8);
            // 1: only away from this node, 2: only towards it (1 forbids entering the piece's start node)
            rd.oneway = !ow ? 0 : (ow == 1) == (start == n) ? 1 : 2;
            if (sign && nb.size() == 2) { const int side = i == 0 ? 1 : 0; rd.sign = st[side]; rd.value = sv[side]; }
            t.roads.push_back(rd);
        }
        out.push_back(std::move(t));
    }
}

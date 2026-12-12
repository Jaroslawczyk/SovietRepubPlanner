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
    if (!gx::NewBuild()) return false;
    const Site s[] = { { kSignAdd, { 0x48, 0x8b, 0xc4, 0x55 } }, { kSignErase, { 0x40, 0x53, 0x48, 0x83 } },
                       { kCrossMode, { 0x48, 0x89, (BYTE)(gx::Dx110() ? 0x74 : 0x5c), 0x24 } } };
    for (auto& k : s) { BYTE b[4]; if (!ReadMem(gx::At(k.rva), b, 4) || memcmp(b, k.head, 4)) { Log("traffic: code at 0x%x is not what was expected - off", k.rva); return false; } }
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
        const int idx = ((int (*)(BYTE*, BYTE*))(gx::At(kPieceIdx)))(m, piece);
        if (idx < 0) return false;
        ((void (*)(BYTE*, int, int, int))(gx::At(kSplit)))(m, idx, at, 0);
        if (!piece[0x140]) ((void (*)(BYTE*, BYTE*, int))(gx::At(kMerge)))(m, piece, -1);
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
        if (piece[0x141]) ((void (*)(BYTE*, BYTE*, int, int, int))(gx::At(kSetKind)))(RoadMgr(), piece, type, sub, -1);
        else {      // planned, not built yet: the game will not modernise it - its kind is set and it is drawn again
            *(int*)(piece + 0x120) = type; *(int*)(piece + 0x124) = sub;
            ((void (*)(BYTE*, BYTE*, int, unsigned char, UINT64))(gx::At(kRebuild)))(RoadMgr(), piece, 0, 1, 0);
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
        ((void (*)(BYTE*, BYTE*, int, unsigned char, UINT64))(gx::At(kRebuild)))(RoadMgr(), piece, 0, 1, 0);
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
    BYTE* G = gx::Game(); BYTE* flag = gx::At(kClickFlag);
    BYTE* oNode = *(BYTE**)(G + 0xf6f0); BYTE* oPiece = *(BYTE**)(G + 0xf6e8);
    const BYTE o9 = G[0xfe9], oc = G[0xfec], oe = G[0xfee], o3 = G[0xff3], of = *flag;
    *(BYTE**)(G + 0xf6f0) = node; *(BYTE**)(G + 0xf6e8) = piece; G[0xfe9] = 1; G[0xfec] = G[0xfee] = G[0xff3] = 0; *flag = 1;
    __try { ((void (*)(BYTE*, int))(gx::At(fn)))(G, arg); } __except (EXCEPTION_EXECUTE_HANDLER) { Log("traffic: call 0x%x faulted", fn); }
    *(BYTE**)(G + 0xf6f0) = oNode; *(BYTE**)(G + 0xf6e8) = oPiece; G[0xfe9] = o9; G[0xfec] = oc; G[0xfee] = oe; G[0xff3] = o3; *flag = of;
}
static bool SignCall(BYTE* node, unsigned char side, int id, int value, bool has) {
    __try {
        if (!has) ((void (*)(BYTE*, BYTE*, unsigned char, int, int))(gx::At(kSignAdd)))(gx::Game(), node, side, id, value);
        else ((bool (*)(BYTE*, BYTE*, unsigned char, int, int))(gx::At(kSignChange)))(gx::Game(), node, side, id, value);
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
// rail vehicles only by bans of their own (a ban for "everyone" is about the road traffic): settings +0xbc 8 tram, 1 train
static const int kWhoTram = 0x10000, kWhoTrain = 0x20000;
static bool BannedStep(BYTE* record, const BYTE* how) {
    int net = 0; ReadMem(how + 0xbc, &net, 4);
    int vehicle = 0; ReadMem(how + 0x24, &vehicle, 4);
    const bool rail = net == 1 || net == 8; if (rail) vehicle = net == 8 ? kWhoTram : kWhoTrain;
    BYTE* parent = nullptr; BYTE* node = nullptr; BYTE* in = nullptr; BYTE* out = nullptr;
    if (!ReadMem(record, &parent, 8) || !parent || !ReadMem(parent + 8, &node, 8) || !node || !ReadMem(parent + 0x10, &in, 8) || !in || !ReadMem(record + 0x10, &out, 8) || !out) return false;
    V3 n; if (!ReadMem(node + 4, &n, 12)) return false;
    BYTE back = 0; ReadMem(how + 3, &back, 1);
    if (back) std::swap(in, out);
    bool no = false;
    AcquireSRWLockShared(&g_banLock);
    for (auto& b : g_bans) {
        if (fabsf(b.x - n.x) >= 2 || fabsf(b.z - n.z) >= 2 || (b.who ? !(vehicle & b.who) : rail)) continue;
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
        BYTE* r = (BYTE*)((void* (*)(size_t))(gx::At(0x890c14)))(0x40);     // the game's new: the search frees it
        memcpy(r, record, 0x40);
        *(BYTE**)r = record; *(BYTE**)(r + 8) = target; *(BYTE**)(r + 0x10) = piece; ++*(int*)(r + 0x38);
        return r;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
static BYTE* HopHook(BYTE* how, BYTE* record, int i) {
    BYTE* out = g_hop(how, record, i);
    return out || *(int*)(how + 0xbc) != 1 || how[3] ? out : GateStep(record, i);     // +3: a search run backwards
}
// ---- a long train drawn whole on the road ----------------------------------------------------------------------------
// On a road the game keeps only ~40 m of the head's way (a car farther back landed on the head), and in the tram gate
// its walk over passed pieces fails (the car was hidden). So from the gate until the tail is clear again the cars are
// put on the head's own recorded way.
// vehicle: +0x398 the head, +0x3a0..+0x3a8 the head's cars, +0x4c4 car turned round, +0xd98 world matrix (rows right,
// up, nose, position), +0xdd8 its inverse, +0xe18 position, +0x1418 drawn; type +0x1748, length type+0x7aa4
struct Way { std::deque<V3> p; V3 cur{}; float since = 1e9f; int odd = 0; };     // odd: heights in a row that jumped     // p: a point every 0.5 m, cur: the head now, since: metres since it was off plain rail
static std::unordered_map<BYTE*, Way> g_way;
static float CarLength(BYTE* v) { BYTE* t = *(BYTE**)(v + 0x1748); return t ? *(float*)(t + 0x7aa4) : 0; }
static float Dist(const V3& a, const V3& b) { return hypotf(a.x - b.x, a.z - b.z); }     // on the map: a jump in height must not count as way
static bool OnWay(const Way& w, float d, V3& out) {     // the point d metres back from the head along its way
    V3 a = w.cur;      // from where the head is now: from the last kept point the cars would jump 0.5 m at a time
    for (const V3& p : w.p) {
        const float l = Dist(a, p);
        if (d <= l && l > 0) { const float t = d / l; out = { a.x + (p.x - a.x) * t, a.y + (p.y - a.y) * t, a.z + (p.z - a.z) * t }; return true; }
        d -= l; a = p;
    }
    if (w.p.size() < 2) return false;
    const V3& p = w.p[w.p.size() - 2]; const float l = Dist(p, a);      // past the recorded way: straight on
    if (l < 0.1f) return false;
    out = { a.x + (a.x - p.x) * d / l, a.y, a.z + (a.z - p.z) * d / l };
    return true;
}
// a way for a head with none: through the cars where they stand (a game just loaded)
static void Seed(Way& w, BYTE* head, const V3& h) {
    w.p.assign(1, h); w.since = 1e9f;
    BYTE* before = head;
    for (BYTE** c = *(BYTE***)(head + 0x3a0); c < *(BYTE***)(head + 0x3a8); ++c) {
        const V3 at = *(V3*)(*c + 0xdc8); const float want = (CarLength(before) + CarLength(*c)) / 2, got = Dist(w.p.back(), at);
        if (got < 0.6f * want || got > 1.4f * want) break;
        w.p.push_back(at); before = *c;
    }
}
// the train has turned about: the head is now where the tail was, and the way behind it is the old one run backwards
static bool TurnAbout(Way& w, const V3& h) {
    size_t k = 0; float best = 1e9f;
    for (size_t i = 0; i < w.p.size(); ++i) { const float d = Dist(w.p[i], h); if (d < best) { best = d; k = i; } }
    if (best > 15) return false;
    std::deque<V3> p{ h };
    for (size_t i = k + 1; i-- > 0;) if (Dist(p.back(), w.p[i]) > 0.3f) p.push_back(w.p[i]);
    if (Dist(p.back(), w.cur) > 0.3f) p.push_back(w.cur);
    w.p.swap(p);
    return true;
}
// the head has just been put in its place (the game's matrix functions, see ComposeHook)
static void Record(BYTE* head) {
    BYTE** first = *(BYTE***)(head + 0x3a0); BYTE** end = *(BYTE***)(head + 0x3a8);
    if (!first || end - first < 2 || end - first > 200) return;      // trucks with a trailer are the game's business
    float total = CarLength(head); for (BYTE** c = first; c < end; ++c) total += CarLength(*c);
    V3 h = *(V3*)(head + 0xdc8);
    Way& w = g_way[head];
    const float moved = w.p.empty() ? 1e9f : Dist(w.p.front(), h);
    // is h behind the newest point? A step back of many metres is the turn at a station (the head jumps to the other
    // end); a long step forward is the head skipping the gate as it takes to the road, and the way stays
    const bool back = w.p.size() > 1 && (h.x - w.p[0].x) * (w.p[0].x - w.p[1].x) + (h.z - w.p[0].z) * (w.p[0].z - w.p[1].z) < 0;
    if (w.p.empty() || fabsf(w.p[0].y) < 0.01f) Seed(w, head, h);
    else if (moved > 100 || (moved > 8 && back)) { if (!TurnAbout(w, h)) Seed(w, head, h); }
    else {
        // the height jumps for a moment at road joints (and reads 0 now and then): such a point keeps the last height;
        // a jump that stays (3 points in a row) is real and is taken (cars rode ~19 m under the road when every step was
        // held to a 10 % slope from a first height of 0)
        if (fabsf(h.y - w.p[0].y) > 0.35f * moved + 0.6f && w.odd < 3) { h.y = w.p[0].y; ++w.odd; }
        else w.odd = 0;
        if (moved >= 0.5f) {
            // the head's reference point steps back a little where the road placing takes over: drop what lies ahead of it
            while (w.p.size() > 1 && (h.x - w.p[0].x) * (w.p[0].x - w.p[1].x) + (h.z - w.p[0].z) * (w.p[0].z - w.p[1].z) < 0) w.p.pop_front();
            w.p.push_front(h); w.since += moved;
            float len = 0; size_t k = 1; while (k < w.p.size() && len < total + 20) { len += Dist(w.p[k - 1], w.p[k]); ++k; }
            w.p.resize(k);
        }
    }
    w.cur = h;
    BYTE* p = *(BYTE**)(head + 0x798);
    if (head[0x67d] || (p && *(int*)(p + 0x12c) != 1)) w.since = 0;      // on a road or in the gate (net 2)
}
static void SeatCar(BYTE* car) {
    BYTE* head = *(BYTE**)(car + 0x398); if (!head) return;
    BYTE** first = *(BYTE***)(head + 0x3a0); BYTE** end = *(BYTE***)(head + 0x3a8);
    if (!first || end - first < 2 || end - first > 200) return;
    auto found = g_way.find(head); if (found == g_way.end()) return;
    const Way& w = found->second;
    float behind = CarLength(head) / 2, total = CarLength(head), mine = -1;
    for (BYTE** c = first; c < end; ++c) { const float l = CarLength(*c); if (*c == car) mine = behind + l / 2; behind += l; total += l; }
    if (mine < 0 || w.since > total + 2) return;      // plain rail: the game's own placing
    V3 at, fore, aft;
    if (!OnWay(w, mine, at) || !OnWay(w, mine - 4, fore) || !OnWay(w, mine + 4, aft)) return;     // not recorded that far yet
    const float way_ = car[0x4c4] ? -1.0f : 1.0f;
    V3 n = { (fore.x - aft.x) * way_, (fore.y - aft.y) * way_, (fore.z - aft.z) * way_ };
    const float nl = sqrtf(n.x * n.x + n.y * n.y + n.z * n.z), rl = sqrtf(n.x * n.x + n.z * n.z); if (nl < 0.1f || rl < 0.1f) return;
    n.y = fminf(fmaxf(n.y, -0.12f * rl), 0.12f * rl);      // never standing on end
    const float len = sqrtf(rl * rl + n.y * n.y); n = { n.x / len, n.y / len, n.z / len };
    const V3 r = { n.z * len / rl, 0, -n.x * len / rl };                                                  // right = up x nose
    const V3 u = { n.y * r.z - n.z * r.y, n.z * r.x - n.x * r.z, n.x * r.y - n.y * r.x };              // up = nose x right
    float* m = (float*)(car + 0xd98); float* inv = (float*)(car + 0xdd8);
    const V3 row[3] = { r, u, n };
    for (int i = 0; i < 3; ++i) {
        m[i * 4] = row[i].x; m[i * 4 + 1] = row[i].y; m[i * 4 + 2] = row[i].z;
        inv[i] = row[i].x; inv[4 + i] = row[i].y; inv[8 + i] = row[i].z;
        inv[12 + i] = -(at.x * row[i].x + at.y * row[i].y + at.z * row[i].z);
    }
    m[12] = at.x; m[13] = at.y; m[14] = at.z;
    *(V3*)(car + 0xe18) = at;
    car[0x1418] = 1;      // the game hides a car it could not place
}
typedef void (*Seat_t)(BYTE*);
static Seat_t g_seatRoad = nullptr, g_seatRail = nullptr;
static SRWLOCK g_wayLock = SRWLOCK_INIT;
static void Placed(BYTE* v);
static void Seat(BYTE* car) {
    AcquireSRWLockExclusive(&g_wayLock);
    __try { SeatCar(car); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    ReleaseSRWLockExclusive(&g_wayLock);
}
static void SeatRoadHook(BYTE* car) { g_seatRoad(car); Seat(car); }
static void SeatRailHook(BYTE* car) { g_seatRail(car); Seat(car); }
typedef void* (*RoadMat_t)(BYTE*, void*, float, BYTE, float, float);
typedef void* (*RailMat_t)(BYTE*, void*, float, float);
static RoadMat_t g_roadMat = nullptr;
static RailMat_t g_railMat = nullptr;
// vehicles through a junction plan their way again when a turn ban there changes: the game's own handling of a rebuilt
// road piece, 0x569160(any, piece), for each road of the junction. Done here, between two vehicles of the vehicle
// thread, and with the trains on a road marked off it (+0x67d) for the call: they are taken for road vehicles there,
// lose their way and stand ("cannot reach", a speed of -1500 km/h, cars thrown about at the next station).
static std::vector<V3> g_replan;      // under g_wayLock
static bool Rebuilt(BYTE* piece) {
    __try { ((void (*)(BYTE*, BYTE*))(gx::At(0x569160)))(RoadMgr(), piece); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool IsTram(BYTE* v) {
    __try { return ((bool (*)(BYTE*, bool))(gx::At(0x6f1920)))(v, false); } __except (EXCEPTION_EXECUTE_HANDLER) { return true; }
}
static void Replan() {
    static const BYTE head11[8] = { 0x48, 0x89, 0x54, 0x24, 0x10, 0x48, 0x89, 0x4c }, head10[8] = { 0x48, 0x89, 0x4c, 0x24, 0x08, 0x41, 0x55, 0x41 };
    const BYTE* head = gx::Dx110() ? head10 : head11;
    std::vector<V3> todo; todo.swap(g_replan);
    if (memcmp(gx::At(0x569160), head, 8)) return;
    std::vector<BYTE*> trains, all;
    if (Vec(gx::At(0xa317e8), all)) for (BYTE* v : all) {
        BYTE* t = nullptr; int cls = 0; BYTE on = 0;
        if (!v || !ReadMem(v + 0x1748, &t, 8) || !t || !ReadMem(t + 0x2b8, &cls, 4) || cls != 4 || !ReadMem(v + 0x67d, &on, 1) || !on) continue;
        if (!IsTram(v)) { trains.push_back(v); v[0x67d] = 0; }
    }
    for (const V3& at : todo) {
        BYTE* n = NodeNear(at, 3); std::vector<BYTE*> pc;
        if (!n || !Vec(n + 0x28, pc, 64)) continue;
        for (BYTE* p : pc) if (!Rebuilt(p)) Log("traffic: re-planning at %.0f %.0f faulted", at.x, at.z);
        Log("traffic: vehicles through %.0f %.0f re-plan (%d roads, %d trains kept out)", at.x, at.z, (int)pc.size(), (int)trains.size());
    }
    for (BYTE* v : trains) v[0x67d] = 1;
}
static void Composed(BYTE* v) {
    AcquireSRWLockExclusive(&g_wayLock);
    if (!g_replan.empty()) Replan();
    __try { Placed(v); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    ReleaseSRWLockExclusive(&g_wayLock);
}
static void* RoadMatHook(BYTE* v, void* at, float a, BYTE b, float c, float d) { void* r = g_roadMat(v, at, a, b, c, d); Composed(v); return r; }
static void* RailMatHook(BYTE* v, void* at, float a, float b) { void* r = g_railMat(v, at, a, b); Composed(v); return r; }
// ---- a train keeps the road's speed limit ----------------------------------------------------------------------------
// The game never limits a railway vehicle on a road. The one leading (speed +0xd44, km/h) is held to the road piece's
// limit (+0x108) and to a speed sign passed on the way (node +0xb8, ids 3 limit / 1 end). Trams are left as they are.
struct Limit { BYTE* piece = nullptr; int sign = 0; };
static std::unordered_map<BYTE*, Limit> g_limit;
static void KeepLimit(BYTE* v) {
    BYTE* t = *(BYTE**)(v + 0x1748);
    if (*(BYTE**)(v + 0x398) || !t || *(int*)(t + 0x2b8) != 4) return;      // a car behind, or not on rails
    BYTE* p = *(BYTE**)(v + 0x798);
    if (!p || *(int*)(p + 0x12c) != 0) { g_limit.erase(v); return; }
    if (((bool (*)(BYTE*, bool))(gx::At(0x6f1920)))(v, false)) return;
    Limit& l = g_limit[v];
    if (l.piece != p) {
        l.piece = p;
        const bool rev = v[0x7a0] != 0;
        BYTE* from = *(BYTE**)(p + (rev ? 0x28 : 0x20)); BYTE* to = *(BYTE**)(p + (rev ? 0x20 : 0x28));
        BYTE* sign = from ? *(BYTE**)(from + 0xb8) : nullptr;
        BYTE** nb = from ? *(BYTE***)(from + 0x10) : nullptr;
        if (sign && nb && (*(BYTE***)(from + 0x18) - nb) == 2) {
            const int side = nb[1] == to ? 0 : 1, id = sign[0x1ab + side];
            if (id == 3) l.sign = *(int*)(sign + 0x1b0 + 4 * side); else if (id == 1) l.sign = 0;
        }
    }
    float cap = *(float*)(p + 0x108); if (l.sign > 0 && l.sign < cap) cap = (float)l.sign;
    float& speed = *(float*)(v + 0xd44);
    if (cap >= 5 && speed > cap) speed = speed - 1 > cap ? speed - 1 : cap;      // brakes, not a jolt
}
// ---- nobody drives into a train ---------------------------------------------------------------------------------------
// The game brakes a vehicle behind a train, not one turning out of a side street into it. A road vehicle about to put
// its nose into a car of a train on the road waits. all vehicles: exe+0xa31800..808
struct Body { V3 at, nose; float half; };
static int InTrain(const std::vector<Body>& t, const V3& p, const V3& nose, float from, float to) {     // the car met by the points from..to of the vehicle's axis, or -1
    for (float d = from; d <= to; d += 1) {
        const float x = p.x + nose.x * d, z = p.z + nose.z * d;
        for (size_t k = 0; k < t.size(); ++k) {
            const Body& b = t[k];
            const float along = (x - b.at.x) * b.nose.x + (z - b.at.z) * b.nose.z, side = (x - b.at.x) * b.nose.z - (z - b.at.z) * b.nose.x;
            if (fabsf(along) < b.half && fabsf(side) < 2 && fabsf(p.y - b.at.y) < 3) return (int)k;     // the other lane is 3.4 m off
        }
    }
    return -1;
}
static std::unordered_map<BYTE*, int> g_held;     // frames waited for a train that stands
static void HoldFor(BYTE* head, float sinceRoad) {
    __try {
        static std::vector<Body> body; body.clear();
        float total = 0;
        BYTE** c = *(BYTE***)(head + 0x3a0); BYTE** end = *(BYTE***)(head + 0x3a8);
        for (BYTE* car = head;; car = *c++) {
            const float len = CarLength(car); total += len;
            body.push_back({ *(V3*)(car + 0xdc8), *(V3*)(car + 0xdb8), len / 2 });
            if (c >= end) break;
        }
        if (sinceRoad > total + 2) return;
        const bool stands = *(float*)(head + 0xd44) < 1;
        BYTE** v = *(BYTE***)(gx::At(0xa31800)); BYTE** last = *(BYTE***)(gx::At(0xa31808));
        if (!v || last - v > 100000) return;
        for (; v < last; ++v) {
            BYTE* o = *v; if (!o || o == head || *(BYTE**)(o + 0x398) || g_way.count(o)) continue;     // another train is the game's business
            BYTE* p = *(BYTE**)(o + 0x798); if (!p || *(int*)(p + 0x12c) != 0) continue;
            const V3 at = *(V3*)(o + 0xdc8);
            if (hypotf(at.x - body[0].at.x, at.z - body[0].at.z) > total + 30) continue;
            const V3 nose = *(V3*)(o + 0xdb8); const float half = CarLength(o) / 2;
            // already inside: let it get out
            const int hit = InTrain(body, at, nose, half + 0.5f, half + 4);
            if (hit < 0 || InTrain(body, at, nose, -half, half) >= 0) { g_held.erase(o); continue; }
            // a train that stands with its head here is giving way to this vehicle: holding it would stop both
            if (stands && (hit == 0 || ++g_held[o] > 900)) continue;
            *(float*)(o + 0xd44) = 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
// the game has just built a vehicle's matrix: the vehicles are moved on a thread of their own, so all this happens
// here and not in the frame tick (from there the cars shook: a frame saw now the old place, now the new one)
// ---- block signals on roads with rails -------------------------------------------------------------------------------
// The game has rail signals only on rails. A signal of the mod stands on a road with tram tracks, for one direction;
// its block runs along that lane to the next signal the same way (or the end of the tracks, at most 600 m). A train or
// tram coming to it waits before it while a car of another rail vehicle is in the block. DistrictPlanner.signals.txt.
struct Sig { V3 p, d; bool busy = false; std::vector<V3> lane; };
static std::vector<Sig> g_sigs;          // under g_wayLock
static bool g_sigDirty = true;
static bool PiecePts(BYTE* e, std::vector<V3>& out) {
    out.clear(); BYTE* v[2] = {}; if (!e || !ReadMem(e + 8, v, 16) || !v[0]) return false;
    const int n = (int)((v[1] - v[0]) / 0x18); if (n < 2 || n > 4096) return false;
    for (int k = 0; k < n; ++k) { V3 q; if (!ReadMem(v[0] + (size_t)k * 0x18, &q, 12)) return false; out.push_back(q); }
    return true;
}
static void SigLoad() {
    static bool done = false; if (done) return; done = true;
    FILE* f = _wfopen((GameDir() + L"DistrictPlanner.signals.txt").c_str(), L"r"); if (!f) return;
    char line[96]; while (fgets(line, sizeof(line), f)) { Sig s; if (sscanf(line, "%f %f %f %f", &s.p.x, &s.p.z, &s.d.x, &s.d.z) == 4) g_sigs.push_back(s); }
    fclose(f);
}
static void SigSave() {
    FILE* f = _wfopen((GameDir() + L"DistrictPlanner.signals.txt").c_str(), L"w"); if (!f) return;
    for (auto& s : g_sigs) fprintf(f, "%.1f %.1f %.3f %.3f\n", s.p.x, s.p.z, s.d.x, s.d.z);
    fclose(f);
}
// the block of signal s: from it along the tracks in its direction, offset to its lane (right of travel)
static void SigBuild(Sig& s, const std::vector<Sig>& all) {
    s.lane.clear();
    std::vector<BYTE*> P; if (!Vec(RoadMgr() + 0x2b0, P)) return;
    BYTE* cur = nullptr; std::vector<V3> pts; size_t at = 0; float best = 6;
    for (BYTE* e : P) {
        int type = 0; if (!e || !ReadMem(e + 0x120, &type, 4) || type != 4) continue;
        std::vector<V3> q; if (!PiecePts(e, q)) continue;
        for (size_t k = 0; k + 1 < q.size(); ++k) { const float d = hypotf(q[k].x - s.p.x, q[k].z - s.p.z); if (d < best) { best = d; cur = e; pts = q; at = k; } }
    }
    if (!cur) return;
    bool rev = (pts[at + 1].x - pts[at].x) * s.d.x + (pts[at + 1].z - pts[at].z) * s.d.z < 0;
    if (rev) { std::reverse(pts.begin(), pts.end()); at = pts.size() - 2 - at; }
    std::vector<V3> line{ { s.p.x, pts[at].y, s.p.z } }; float len = 0;
    for (int hop = 0; hop < 40 && len < 600; ++hop) {
        for (size_t k = at + 1; k < pts.size(); ++k) {
            const V3& q = pts[k]; len += hypotf(q.x - line.back().x, q.z - line.back().z);
            for (const Sig& o : all) {      // the next signal this way ends the block
                if (&o == &s || o.d.x * s.d.x + o.d.z * s.d.z < 0.7f || len < 5) continue;
                if (hypotf(o.p.x - q.x, o.p.z - q.z) < 4) { line.push_back(o.p); goto done; }
            }
            line.push_back(q);
        }
        {   // on along the straightest piece with tracks from the end node
            BYTE* node = *(BYTE**)(cur + (rev ? 0x20 : 0x28)); std::vector<BYTE*> pc; if (!node || !Vec(node + 0x28, pc, 64)) break;
            const V3 a = line[line.size() - 2], b = line.back(); const float hl = std::max(0.01f, hypotf(b.x - a.x, b.z - a.z));
            BYTE* next = nullptr; float bestDot = 0.8f; bool nrev = false; std::vector<V3> npts;
            for (BYTE* e : pc) {
                int type = 0; if (e == cur || !ReadMem(e + 0x120, &type, 4) || type != 4) continue;
                std::vector<V3> q; if (!PiecePts(e, q)) continue;
                const bool r = hypotf(q.front().x - b.x, q.front().z - b.z) > hypotf(q.back().x - b.x, q.back().z - b.z);
                if (r) std::reverse(q.begin(), q.end());
                const size_t k = std::min<size_t>(3, q.size() - 1); const float dl = std::max(0.01f, hypotf(q[k].x - q[0].x, q[k].z - q[0].z));
                const float dot = ((q[k].x - q[0].x) * (b.x - a.x) + (q[k].z - q[0].z) * (b.z - a.z)) / (dl * hl);
                if (dot > bestDot) { bestDot = dot; next = e; nrev = r; npts = q; }
            }
            if (!next) break;
            cur = next; rev = nrev; pts = npts; at = 0;
        }
    }
done:
    for (size_t k = 0; k < line.size(); ++k) {      // the lane: 1.75 m right of travel
        const V3 a = line[k == 0 ? 0 : k - 1], b = line[k == 0 ? std::min<size_t>(1, line.size() - 1) : k];
        const float l = std::max(0.01f, hypotf(b.x - a.x, b.z - a.z)), rx = (b.z - a.z) / l, rz = -(b.x - a.x) / l;
        s.lane.push_back({ line[k].x + rx * 1.75f, line[k].y, line[k].z + rz * 1.75f });
    }
    if (s.lane.size() == 1) s.lane.clear();
}
static bool InBlock(const Sig& s, const V3& p) {
    for (size_t k = 0; k + 1 < s.lane.size(); ++k) {
        const V3 &a = s.lane[k], &b = s.lane[k + 1]; const float dx = b.x - a.x, dz = b.z - a.z, l2 = std::max(0.0001f, dx * dx + dz * dz);
        const float t = std::clamp(((p.x - a.x) * dx + (p.z - a.z) * dz) / l2, 0.0f, 1.0f);
        if (hypotf(p.x - a.x - dx * t, p.z - a.z - dz * t) < 2.0f) return true;
    }
    return false;
}
static bool IsRail(BYTE* o) { BYTE* t = *(BYTE**)(o + 0x1748); if (!t) return false; const int c = *(int*)(t + 0x2b8); return c == 3 || c == 4; }
static bool BlockBusy(const Sig& s, BYTE* self) {
    BYTE** v = *(BYTE***)(gx::At(0xa31800)); BYTE** last = *(BYTE***)(gx::At(0xa31808));
    if (!v || last - v > 100000) return false;
    for (; v < last; ++v) {
        BYTE* o = *v; if (!o || o == self || (self && *(BYTE**)(o + 0x398) == self) || !IsRail(o)) continue;
        if (InBlock(s, *(V3*)(o + 0xdc8))) return true;
    }
    return false;
}
static std::unordered_map<BYTE*, std::pair<V3, V3>> g_sigDir;     // a rail vehicle's last place and way of travel
static V3 TravelDir(BYTE* v) {      // from the last places: the nose of a train that turned round points back
    const V3 h = *(V3*)(v + 0xdc8);
    auto& m = g_sigDir[v];
    const float mv = hypotf(h.x - m.first.x, h.z - m.first.z);
    if (mv > 0.2f && mv < 20) m.second = { (h.x - m.first.x) / mv, 0, (h.z - m.first.z) / mv };
    if (mv > 0.2f) m.first = h;
    return m.second;
}
// ---- a train keeps its distance ---------------------------------------------------------------------------------------
// The game does not brake a railway vehicle for what is ahead on a road (a tram stood, the train drove into it, in game
// 2026-12-10). A train head looks along its lane (2 m either side, 80 m on) and holds a speed it can stop from 3 m short
// of the nearest vehicle there: v^2 = v_ahead^2 + 2 * 1.5 m/s2 * gap. On the rails too, for the cars of other trains:
// the game's rail blocks do not see a train whose head is on a road (one stood at a red light with its tail still on the
// rails before the gate, the next train drove into it, in game 2026-12-10).
static void KeepGap(BYTE* v, const V3& d) {
    __try {
        BYTE* p = *(BYTE**)(v + 0x798); if (!p || (d.x == 0 && d.z == 0)) return;
        const bool road = *(int*)(p + 0x12c) == 0;
        const V3 h = *(V3*)(v + 0xdc8); const float half = CarLength(v) / 2;
        BYTE** o = *(BYTE***)(gx::At(0xa31800)); BYTE** last = *(BYTE***)(gx::At(0xa31808));
        if (!o || last - o > 100000) return;
        float cap = 1e9f;
        for (; o < last; ++o) {
            BYTE* w = *o; if (!w || w == v || *(BYTE**)(w + 0x398) == v || (!road && !IsRail(w))) continue;
            const V3 at = *(V3*)(w + 0xdc8);
            const float along = (at.x - h.x) * d.x + (at.z - h.z) * d.z, side = (at.x - h.x) * d.z - (at.z - h.z) * d.x;
            if (along <= 0 || along > 80 + half || fabsf(side) > 2.0f || fabsf(at.y - h.y) > 3) continue;
            const float gap = along - half - CarLength(w) / 2 - 3, ahead = std::max(0.0f, *(float*)(w + 0xd44)) / 3.6f;
            const float c = gap > 0 ? sqrtf(ahead * ahead + 2 * 1.5f * gap) * 3.6f : 0;
            if (c < cap) cap = c;
        }
        float& speed = *(float*)(v + 0xd44);
        if (speed > cap) speed = cap;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
static void SignalHold(BYTE* v, const V3& d) {
    if (g_sigs.empty() || (d.x == 0 && d.z == 0)) return;      // on the road or still on the rails before it
    const V3 h = *(V3*)(v + 0xdc8);
    float& speed = *(float*)(v + 0xd44);
    const float half = CarLength(v) / 2;
    for (const Sig& s : g_sigs) {
        if (s.lane.size() < 2 || s.d.x * d.x + s.d.z * d.z < 0.7f) continue;
        const V3& a = s.lane[0]; const float along = (a.x - h.x) * d.x + (a.z - h.z) * d.z, side = (a.x - h.x) * d.z - (a.z - h.z) * d.x;
        if (along < half - 1 || along > 200 || fabsf(side) > 2.5f) continue;      // not ahead in this lane, or already at it
        if (!BlockBusy(s, v)) continue;
        const float stop = along - half - 4, cap = stop > 0 ? sqrtf(2 * 1.2f * stop) * 3.6f : 0;    // brakes to stand 4 m short
        if (speed > cap) speed = cap;
    }
}
// test: fill the tanks of rail vehicles (the vehicle window, 0x813a40: fuel = sum over the units of +0x5f0, tank =
// the type's +0x86d4, both in m3 (shown x1000 as litres); +0x5fc set = stands without fuel, 0x1c54d0)
static void FuelTest(bool fill) {
    BYTE** v = *(BYTE***)(gx::At(0xa31800)); BYTE** last = *(BYTE***)(gx::At(0xa31808));
    if (!v || last - v > 100000) return;
    int n = 0;
    for (; v < last; ++v) {
        __try {
            BYTE* o = *v; if (!o || !IsRail(o)) continue;
            BYTE* t = *(BYTE**)(o + 0x1748); const float tank = *(float*)(t + 0x86d4); if (tank <= 0) continue;
            Log("trfuel %p class %d fuel %.0f of %.0f l, empty %d", o, *(int*)(t + 0x2b8), *(float*)(o + 0x5f0) * 1000, tank * 1000, o[0x5fc]);
            if (fill) { *(float*)(o + 0x5f0) = tank; o[0x5fc] = 0; ++n; }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    if (fill) Log("trfuel: %d tanks filled", n);
}
static void SigTick() {      // game thread: the blocks and how they stand, every 2 s or on a change
    static DWORD t = 0; if (!g_sigDirty && GetTickCount() - t < 2000) return; t = GetTickCount();
    AcquireSRWLockExclusive(&g_wayLock);
    SigLoad();
    __try {
        for (auto& s : g_sigs) SigBuild(s, g_sigs);
        for (auto& s : g_sigs) s.busy = BlockBusy(s, nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    g_sigDirty = false;
    ReleaseSRWLockExclusive(&g_wayLock);
}
// ---- no overtaking before a junction or on a road with rails ----------------------------------------------------------
// The game overtakes in the oncoming lane up to the stop line: in a queue at a red light a bus ended beside the one it
// passed (in game 2026-12-10). Its own "no overtaking" (sign 0x1d, 0x6d0b91) is the vehicle's byte +0xd38; a road vehicle
// gets it in the last 100 m before a node with 3+ roads and on a road with tram tracks (trains and trams in the lanes),
// and loses it again past them unless a sign of the game set it.
static std::unordered_map<BYTE*, bool> g_noPass;     // vehicles whose +0xd38 the mod set
static void NoOvertake(BYTE* v) {
    __try {
        BYTE* t = *(BYTE**)(v + 0x1748); if (!t || *(int*)(t + 0x2b8) != 1) return;      // cars, buses, lorries
        BYTE* p = *(BYTE**)(v + 0x798); if (!p || *(int*)(p + 0x12c) != 0) return;
        BYTE* to = *(BYTE**)(p + (v[0x7a0] ? 0x20 : 0x28));
        bool zone = *(int*)(p + 0x120) == 4;
        if (!zone && to) {
            BYTE** nb = *(BYTE***)(to + 0x10); BYTE** ne = *(BYTE***)(to + 0x18);
            const V3 n = *(V3*)(to + 4), h = *(V3*)(v + 0xdc8);
            zone = nb && ne - nb >= 3 && ne - nb < 16 && hypotf(n.x - h.x, n.z - h.z) < 100;
        }
        if (zone) { if (!v[0xd38]) { v[0xd38] = 1; g_noPass[v] = true; } }
        else if (g_noPass.erase(v)) v[0xd38] = 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
static void Placed(BYTE* v) {
    BYTE* head = *(BYTE**)(v + 0x398);
    if (!head) {      // a head comes before its cars in a frame
        BYTE** first = *(BYTE***)(v + 0x3a0); BYTE** end = *(BYTE***)(v + 0x3a8);
        const bool train = first && end - first >= 2;
        if (train) { Record(v); KeepLimit(v); }
        if (IsRail(v)) { const V3 d = TravelDir(v); SignalHold(v, d); if (train) KeepGap(v, d); }      // trains and trams on a road
        else NoOvertake(v);
        return;
    }
    SeatCar(v);
    BYTE** end = *(BYTE***)(head + 0x3a8);
    auto found = g_way.find(head);
    if (found != g_way.end() && end && v == end[-1]) HoldFor(head, found->second.since);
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
    const bool old = gx::Dx110();      // the two cost functions start differently in the DirectX 11.0 build
    const BYTE h1[8] = { 0x40, 0x53, 0x56, 0x57, 0x41, 0x55, 0x48, 0x81 }, h2[8] = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74 };
    const BYTE o1[8] = { 0x48, 0x8b, 0xc4, 0x4c, 0x89, 0x40, 0x18, 0x53 }, o2[8] = { 0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74 };
    if (!Ok() || memcmp(gx::At(0x59f970), old ? o1 : h1, 8) || memcmp(gx::At(0x5a0500), old ? o2 : h2, 8)) { Log("traffic: the path finder is not what was expected - no turn restrictions"); return false; }
    g_cost1 = (Cost_t)gx::Detour(0x59f970, old ? 19 : 17, (void*)&CostHook1);
    g_cost2 = (Cost_t)gx::Detour(0x5a0500, 15, (void*)&CostHook2);
    done = g_cost1 && g_cost2;
    const BYTE h3[8] = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c };
    if (done && !memcmp(gx::At(0x5a6b60), h3, 8)) g_hop = (Hop_t)gx::Detour(0x5a6b60, 15, (void*)&HopHook);
    const BYTE h4[8] = { 0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x08, 0x48 }, h5[8] = { 0x48, 0x8b, 0xc4, 0x55, 0x53, 0x48, 0x8d, 0x68 };
    if (g_hop && !memcmp(gx::At(0x6d9850), h4, 8) && !memcmp(gx::At(0x6d8ec0), h5, 8)) {
        g_seatRoad = (Seat_t)gx::Detour(0x6d9850, 16, (void*)&SeatRoadHook);
        g_seatRail = (Seat_t)gx::Detour(0x6d8ec0, 16, (void*)&SeatRailHook);
        const BYTE m1[8] = { 0x48, 0x8b, 0xc4, 0x55, 0x56, 0x57, 0x41, 0x55 }, m2[8] = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x81 };
        if (!memcmp(gx::At(0x6e18c0), m1, 8) && !memcmp(gx::At(0x6e3de0), m2, 8)) {
            g_roadMat = (RoadMat_t)gx::Detour(0x6e18c0, 15, (void*)&RoadMatHook);
            g_railMat = (RailMat_t)gx::Detour(0x6e3de0, 20, (void*)&RailMatHook);
        }
    }
    Log("traffic: turn restrictions in the path finder %s, trains through tram gates %s", done ? "installed" : "FAILED", g_hop ? "on" : "off");
    return done == 1;
}
// test: the game's path finder from one building to another, as its own code calls it (0x138d10..0x138df8)
static bool Solve(BYTE* a, BYTE* b, void* out, int vehicle, float mass, int trailer) {
    static BYTE obj[0x2000];
    __try {
        ((void (*)(void*))(gx::At(0x1051c0)))(obj);
        *(UINT64*)(obj + 0xb8) = 2; obj[0xa] = 1; obj[5] = 1; *(float*)(obj + 0x40) = 100; obj[0xd] = 1;
        if (vehicle) { obj[0xc] = 1; *(int*)(obj + 0x24) = vehicle; *(float*)(obj + 0x38) = mass; obj[0x15] = (BYTE)trailer; }
        auto add = (void (*)(void*, void*, float, unsigned char, float))(gx::At(0x5aa0a0));
        add(obj, a, 0, 1, -1); add(obj, b, 0, 1, -1);
        ((void (*)(void*))(gx::At(0x5a8900)))(obj);
        ((void (*)(void*, void*))(gx::At(0x5ab660)))(obj, out);
        ((void (*)(void*))(gx::At(0x105300)))(obj);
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
        } else if (c.kind == 6) {   // vehicles through the junction plan again, on the vehicle thread (Replan)
            AcquireSRWLockExclusive(&g_wayLock); g_replan.push_back(c.p); ReleaseSRWLockExclusive(&g_wayLock);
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
    LoadBans(); InstallFilter(); SigTick();
    Run();
    if (DeleteFileW((GameDir() + L"DistrictPlanner.trcount").c_str())) { InstallFilter(); Log("trcount: steps asked %ld, refused %ld, bans %d", g_steps, g_banHits, (int)g_banN); }
    {   std::wstring fn = GameDir() + L"DistrictPlanner.trfuel";       // test: "1" fill the tanks of rail vehicles, "0" only log them
        FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { int fill = 0; fscanf(f, "%d", &fill); fclose(f); if (DeleteFileW(fn.c_str())) FuelTest(fill != 0); } }
    {   std::wstring fn = GameDir() + L"DistrictPlanner.trsig";        // test: "x z dx dz 0|1" - a block signal on / off
        FILE* f = _wfopen(fn.c_str(), L"r"); if (f) { V3 p{}, d{}; int on = 0; const bool got = fscanf(f, "%f %f %f %f %d", &p.x, &p.z, &d.x, &d.z, &on) == 5; fclose(f);
            if (DeleteFileW(fn.c_str()) && got) { SignalSet(p, d, on != 0); Log("trsig %.0f %.0f %d", p.x, p.z, on); } } }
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
void SignalList(std::vector<RailSignal>& out) {
    out.clear();
    AcquireSRWLockShared(&trf::g_wayLock);
    for (auto& s : trf::g_sigs) { RailSignal r; r.p = s.p; r.d = s.d; r.busy = s.busy; r.lane = s.lane; out.push_back(std::move(r)); }
    ReleaseSRWLockShared(&trf::g_wayLock);
}
void SignalSet(const V3& p, const V3& d, bool on) {
    AcquireSRWLockExclusive(&trf::g_wayLock);
    trf::SigLoad();
    auto& v = trf::g_sigs; const float l = std::max(0.01f, hypotf(d.x, d.z));
    v.erase(std::remove_if(v.begin(), v.end(), [&](const trf::Sig& s) { return hypotf(s.p.x - p.x, s.p.z - p.z) < 6 && (s.d.x * d.x + s.d.z * d.z) / l > 0.7f; }), v.end());
    if (on) { trf::Sig s; s.p = p; s.d = { d.x / l, 0, d.z / l }; v.push_back(s); }
    trf::SigSave(); trf::g_sigDirty = true;
    ReleaseSRWLockExclusive(&trf::g_wayLock);
}
void TurnList(std::vector<TurnBan>& out) { trf::LoadBans(); AcquireSRWLockShared(&trf::g_banLock); out = trf::g_bans; ReleaseSRWLockShared(&trf::g_banLock); }
void TurnSet(const TurnBan& b, bool banned) {
    trf::LoadBans();
    AcquireSRWLockExclusive(&trf::g_banLock);
    auto& v = trf::g_bans;
    v.erase(std::remove_if(v.begin(), v.end(), [&](const TurnBan& o) { return o.who == b.who && fabsf(o.x - b.x) < 2 && fabsf(o.z - b.z) < 2 && trf::DegNear(o.from, b.from) && trf::DegNear(o.to, b.to); }), v.end());
    if (banned) v.push_back(b);
    trf::g_banN = (int)v.size(); trf::SaveBans();
    ReleaseSRWLockExclusive(&trf::g_banLock);
    trf::InstallFilter();
    TrafficQueue({ 6, { b.x, 0, b.z }, { b.x, 0, b.z } });      // and at once, not at the end of the trip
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
        if (cross && t.cross == 2) { float tm = 0; ReadMem(cross + 0xdc, &tm, 4); t.lit = tm < 120; }   // 0x23e730/0x240c30: without a fed substation in reach the phase never changes and the timer +0xdc only grows (+0xd2 drops for a moment in weak wind)
        if (nb.size() < 3 && !sign) continue;       // only junctions and signs are of interest
        BYTE st[2]{}; int sv[2]{}; if (sign) { ReadMem(sign + 0x1ab, st, 2); ReadMem(sign + 0x1b0, sv, 8); }
        for (size_t i = 0; i < nb.size(); ++i) {
            TrRoad rd{}; rd.deg = trf::PieceDeg(n, pc[i]); if (rd.deg < 0) continue;
            ReadMem(nb[i] + 4, &rd.to, 12);
            int ow = 0; ReadMem(pc[i] + 0x1bc, &ow, 4); BYTE* start = nullptr; ReadMem(pc[i] + 0x20, &start, 8);
            // 1: only away from this node, 2: only towards it (1 forbids entering the piece's start node)
            rd.oneway = !ow ? 0 : (ow == 1) == (start == n) ? 1 : 2;
            if (sign && nb.size() == 2) { const int side = i == 0 ? 1 : 0; rd.sign = st[side]; rd.value = sv[side]; }
            ReadMem(pc[i] + 0x120, &rd.type, 4);
            if (nb.size() >= 3) {       // the road's own course, for lanes drawn on it
                BYTE* v[2] = {}; ReadMem(pc[i] + 8, v, 16); const int cnt = v[0] ? (int)((v[1] - v[0]) / 0x18) : 0;
                if (cnt >= 2 && cnt < 4096) {
                    V3 a, z; ReadMem(v[0], &a, 12); ReadMem(v[0] + (size_t)(cnt - 1) * 0x18, &z, 12);
                    const bool fromStart = hypotf(a.x - t.p.x, a.z - t.p.z) <= hypotf(z.x - t.p.x, z.z - t.p.z);
                    float run = 0;
                    for (int k = 0; k < cnt && run < 60; ++k) {
                        V3 q; if (!ReadMem(v[0] + (size_t)(fromStart ? k : cnt - 1 - k) * 0x18, &q, 12)) break;
                        if (!rd.line.empty()) run += hypotf(q.x - rd.line.back().x, q.z - rd.line.back().z);
                        rd.line.push_back(q);
                    }
                }
            }
            t.roads.push_back(rd);
        }
        out.push_back(std::move(t));
    }
}

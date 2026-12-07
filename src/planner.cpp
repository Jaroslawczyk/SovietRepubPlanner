// District layout inside an arbitrary outline: a street with bus stops, strips of buildings on both
// sides of footpaths, services next to the street, steep spots skipped.
#include "common.h"
#include <cmath>
#include <algorithm>
#include <queue>
#include <deque>
#include <chrono>
// when the current MakePlan started: all its passes together stay within about a minute
static thread_local std::chrono::steady_clock::time_point g_planStart;

bool PolyScan(const std::vector<V2>& poly, float v, float& left, float& right) {
    std::vector<float> xs;
    size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const V2& a = poly[i]; const V2& b = poly[(i + 1) % n];
        if ((a.v <= v && b.v > v) || (b.v <= v && a.v > v))
            xs.push_back(a.u + (v - a.v) / (b.v - a.v) * (b.u - a.u));
    }
    std::sort(xs.begin(), xs.end());
    float best = 0; bool ok = false;
    for (size_t i = 0; i + 1 < xs.size(); i += 2)
        if (xs[i + 1] - xs[i] > best) { best = xs[i + 1] - xs[i]; left = xs[i]; right = xs[i + 1]; ok = true; }
    return ok;
}

bool PolyContains(const std::vector<V2>& poly, float u, float v) {
    bool in = false;
    size_t n = poly.size();
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        const V2& a = poly[i]; const V2& b = poly[j];
        if (((a.v > v) != (b.v > v)) && (u < (b.u - a.u) * (v - a.v) / (b.v - a.v) + a.u)) in = !in;
    }
    return in;
}

// Every span inside the outline at height v (a concave outline - an L, a U, a bite - has several; streets go along each
// one, not only along the widest: the rest of such a district had no street, user screenshot 2026-11-29).
static std::vector<std::pair<float, float>> PolyScanAll(const std::vector<V2>& poly, float v) {
    std::vector<float> xs;
    size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const V2& a = poly[i]; const V2& b = poly[(i + 1) % n];
        if ((a.v <= v && b.v > v) || (b.v <= v && a.v > v)) xs.push_back(a.u + (v - a.v) / (b.v - a.v) * (b.u - a.u));
    }
    std::sort(xs.begin(), xs.end());
    std::vector<std::pair<float, float>> out;
    for (size_t i = 0; i + 1 < xs.size(); i += 2) out.push_back({ xs[i], xs[i + 1] });
    return out;
}
// The outline moved d metres inward (mitred corners, sharp ones clamped).
static std::vector<V2> InsetPoly(const std::vector<V2>& p, float d) {
    size_t n = p.size(); if (n < 3) return p;
    float area2 = 0;
    for (size_t i = 0; i < n; ++i) { const V2& a = p[i]; const V2& b = p[(i + 1) % n]; area2 += a.u * b.v - b.u * a.v; }
    float sgn = area2 > 0 ? 1.0f : -1.0f;
    std::vector<V2> out(n);
    for (size_t i = 0; i < n; ++i) {
        const V2& p0 = p[(i + n - 1) % n]; const V2& p1 = p[i]; const V2& p2 = p[(i + 1) % n];
        float l1 = std::max(0.01f, hypotf(p1.u - p0.u, p1.v - p0.v)), l2 = std::max(0.01f, hypotf(p2.u - p1.u, p2.v - p1.v));
        V2 n1{ -(p1.v - p0.v) / l1 * sgn, (p1.u - p0.u) / l1 * sgn }, n2{ -(p2.v - p1.v) / l2 * sgn, (p2.u - p1.u) / l2 * sgn };
        float k = d / std::max(0.3f, 1 + n1.u * n2.u + n1.v * n2.v);
        out[i] = { p1.u + (n1.u + n2.u) * k, p1.v + (n1.v + n2.v) * k };
    }
    return out;
}
// Distance along (du, dv) from (u, v) to the first crossing of the outline, or -1.
static float RayToPoly(const std::vector<V2>& poly, float u, float v, float du, float dv) {
    float best = -1; size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const V2& a = poly[i]; const V2& b = poly[(i + 1) % n];
        float eu = b.u - a.u, ev = b.v - a.v, den = du * ev - dv * eu;
        if (fabsf(den) < 1e-6f) continue;
        float t = ((a.u - u) * ev - (a.v - v) * eu) / den, s = ((a.u - u) * dv - (a.v - v) * du) / den;
        if (t > 0.01f && s >= 0 && s <= 1 && (best < 0 || t < best)) best = t;
    }
    return best;
}

namespace {
struct Item { int type; float w, d; bool rotated; int rot; };
const float kApron = 8.0f, kSide = 1.5f;
// A power substation keeps 14 m free on both sides of its lot (user, 2026-11-18: substations boxed in by rows of houses
// could not be reached by any overhead line - the poles before its ports need that room). The lot is simply wider; the
// model stays in its middle.
static Item PowerRoom(Item it) { it.w += 28.0f; return it; }   // extra depth / width the game needs beyond the model's bounding box

// A model point after "rot" quarter turns, in plan axes (model X along +u, +v, -u, -v).
V2 Turn(int rot, float x, float z) {
    switch (rot & 3) { case 0: return { x, z }; case 1: return { -z, x }; case 2: return { -x, -z }; default: return { z, -x }; }
}
// Where a house's origin goes so that its footprint centre stays at (pb.u, pb.v), after the optional housing variety:
// mirrored houses (the game's mirror flag negates the model z; a half turn brings an entrance on the z side back to the
// same row side, so the house is flipped left-right) and a small extra turn, as much as the lot leaves room for.
static void SetOrigin(Placed& pb, const PlanInput& in, size_t idx) {
    const BuildingType& t = catalog::All()[pb.type];
    if (t.category == "LIVING" && !pb.stop && (in.houseMirror || in.houseTilt > 0)) {
        unsigned h = (in.seed + 1) * 2654435761u ^ (unsigned)(idx * 40503u + 17); h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
        // mirror whole rows, not every other house: a mirrored neighbour brings two off-centre entrances side by side and
        // the game refused one of the two links (in-game: 7 of 12 unjoined houses were mirrored ones)
        int rowKey = (pb.rot & 1) ? (int)lroundf(pb.u / 4) : (int)lroundf(pb.v / 4);
        unsigned hr = (in.seed + 7) * 2246822519u ^ (unsigned)(rowKey * 3266489917u); hr ^= hr >> 15; hr *= 0x27d4eb2du; hr ^= hr >> 13;
        bool keepPlain = false;             // the previous round found no footpath to this house mirrored
        for (auto& q : in.noMirror) if (fabsf(q.u - pb.u) < 1.5f && fabsf(q.v - pb.v) < 1.5f) keepPlain = true;
        if (in.houseMirror && (hr & 1) && !keepPlain) {
            pb.mirror = true;
            const Conn* c = nullptr;
            for (auto& k : t.conns) if (k.kind == 0) { c = &k; break; }
            if (c && fabsf(c->dz) >= fabsf(c->dx)) pb.rot = (pb.rot + 2) & 3;
        }
        if (in.houseTilt > 0) {
            float a = ((h >> 8) % 2001 / 1000.0f - 1.0f) * in.houseTilt / 57.29578f;
            for (int k = 0; k < 8 && fabsf(a) > 0.002f; ++k) {     // the turned model must stay within its lot
                float c = cosf(a), s2 = fabsf(sinf(a));
                if ((pb.w * c + pb.d * s2) / 2 <= pb.w / 2 + 0.7f && (pb.w * s2 + pb.d * c) / 2 <= pb.d / 2 + 2.5f) break;
                a *= 0.6f;
            }
            pb.tilt = fabsf(a) > 0.002f ? a : 0.0f;
        }
    }
    V2 off = PlacedTurn(pb, t.cx, t.cz);
    pb.ou = pb.u - off.u; pb.ov = pb.v - off.v;
}
// A pedestrian exit at the same point as a road exit (pool, school: one door for cars and people): the driveway takes
// it and no footpath is led there (user, 2026-11-28: road first, footpaths to the other exits). Only when the building
// has another pedestrian exit; a building with nothing else keeps it.
static bool SharedWithRoad(const BuildingType& t, const Conn& c) {
    if (c.kind != 0) return false;
    bool shared = false, other = false;
    for (auto& k : t.conns) if (k.kind == 1 && hypotf(k.x - c.x, k.z - c.z) < 3.0f) shared = true;
    if (!shared) return false;
    for (auto& k : t.conns) if (k.kind == 0 && &k != &c) {
        bool ks = false;
        for (auto& q : t.conns) if (q.kind == 1 && hypotf(q.x - k.x, q.z - k.z) < 3.0f) ks = true;
        if (!ks) other = true;
    }
    return other;
}
// Quarter turns that make the entrance (the first footpath connection, else the first road one) face +v.
int EntranceTurn(const BuildingType& b) {
    const Conn* c = nullptr;
    for (auto& k : b.conns) if (k.kind == 0) { c = &k; break; }
    if (!c) for (auto& k : b.conns) if (k.kind == 1) { c = &k; break; }
    if (!c) return -1;
    if (fabsf(c->dz) >= fabsf(c->dx)) return c->dz > 0 ? 0 : 2;
    return c->dx > 0 ? 1 : 3;
}
// The housing seed: a fixed shuffle of a queue of houses or services (0 = leave the order as it is).
static void SeedShuffle(std::vector<Item>& v, unsigned seed, unsigned salt) {
    if (!seed || v.size() < 2) return;
    unsigned s = seed * 2654435761u + salt;
    for (size_t i = v.size() - 1; i > 0; --i) { s = s * 1664525u + 1013904223u; std::swap(v[i], v[(s >> 8) % (i + 1)]); }
}
Item MakeItem(int type) {
    const BuildingType& b = catalog::All()[type];
    int rot = EntranceTurn(b);
    if (rot < 0) rot = b.sz > b.sx ? 1 : 0;                         // no connections: long side along the path
    Item it{ type, b.sx, b.sz, (rot & 1) != 0, rot };
    if (it.rotated) std::swap(it.w, it.d);
    it.w += kSide; it.d += kApron;   // room for the entrance apron / construction zone the game adds around a building
    return it;
}

// Walking distance along the plan's own lines from every building to the nearest source building (stops, shops...):
// footpaths (also the walking lines along streets), streets (people walk on their edges) and driveways. Lines are cut
// at every joint, crossing and attach point; a building joins the net at the line point nearest its centre (up to its
// half size + 25 m away). -1 = no way to any source (or the building is not joined).
struct WalkNet {
    struct Edge { int to; float len; };
    std::vector<V2> nodes;
    std::vector<std::vector<Edge>> adj;
    std::vector<int> bNode; std::vector<float> bOff;   // per building: its node and the walk from the house to it
    int Node(float u, float v) {
        for (size_t i = 0; i < nodes.size(); ++i) if (fabsf(nodes[i].u - u) < 1.5f && fabsf(nodes[i].v - v) < 1.5f) return (int)i;
        nodes.push_back({ u, v }); adj.emplace_back(); return (int)nodes.size() - 1;
    }
    explicit WalkNet(const PlanResult& r) {
        std::vector<PathSeg> segs = r.paths;
        for (auto& p : r.roads) segs.push_back({ p.u1, p.v1, p.u2, p.v2 });
        for (auto& p : r.drives) segs.push_back(p);
        size_t n = segs.size();
        auto proj = [&](const PathSeg& s, float u, float v, float& t) {
            float du = s.u2 - s.u1, dv = s.v2 - s.v1, L2 = du * du + dv * dv;
            t = L2 > 1e-6f ? std::clamp(((u - s.u1) * du + (v - s.v1) * dv) / L2, 0.0f, 1.0f) : 0.0f;
            return hypotf(s.u1 + du * t - u, s.v1 + dv * t - v);
        };
        std::vector<std::vector<float>> cuts(n, std::vector<float>{ 0.0f, 1.0f });
        for (size_t i = 0; i < n; ++i) for (size_t j = 0; j < n; ++j) if (i != j) {
            float t;
            if (proj(segs[i], segs[j].u1, segs[j].v1, t) < 1.5f) cuts[i].push_back(t);
            if (proj(segs[i], segs[j].u2, segs[j].v2, t) < 1.5f) cuts[i].push_back(t);
            if (j < i) continue;
            const PathSeg &a = segs[i], &b = segs[j];   // proper crossing
            float ru = a.u2 - a.u1, rv = a.v2 - a.v1, su = b.u2 - b.u1, sv = b.v2 - b.v1, den = ru * sv - rv * su;
            if (fabsf(den) < 1e-6f) continue;
            float ta = ((b.u1 - a.u1) * sv - (b.v1 - a.v1) * su) / den, tb = ((b.u1 - a.u1) * rv - (b.v1 - a.v1) * ru) / den;
            if (ta > 0 && ta < 1 && tb > 0 && tb < 1) { cuts[i].push_back(ta); cuts[j].push_back(tb); }
        }
        // attach points of the buildings
        size_t nb = r.buildings.size();
        std::vector<int> bSeg(nb, -1); std::vector<float> bT(nb, 0); bOff.assign(nb, 0); bNode.assign(nb, -1);
        for (size_t k = 0; k < nb; ++k) {
            const Placed& b = r.buildings[k];
            float best = std::max(b.w, b.d) / 2 + 25, t;
            for (size_t i = 0; i < n; ++i) { float d = proj(segs[i], b.u, b.v, t); if (d < best) { best = d; bSeg[k] = (int)i; bT[k] = t; } }
            if (bSeg[k] >= 0) { cuts[bSeg[k]].push_back(bT[k]); bOff[k] = best; }
        }
        for (size_t i = 0; i < n; ++i) {
            auto& c = cuts[i];
            std::sort(c.begin(), c.end());
            const PathSeg& s = segs[i];
            int prev = -1; float prevT = 0;
            for (float t : c) {
                int id = Node(s.u1 + (s.u2 - s.u1) * t, s.v1 + (s.v2 - s.v1) * t);
                if (prev >= 0 && id != prev) {
                    float len = (t - prevT) * hypotf(s.u2 - s.u1, s.v2 - s.v1);
                    adj[prev].push_back({ id, len }); adj[id].push_back({ prev, len });
                }
                prev = id; prevT = t;
            }
        }
        for (size_t k = 0; k < nb; ++k) if (bSeg[k] >= 0) {
            const PathSeg& s = segs[bSeg[k]];
            bNode[k] = Node(s.u1 + (s.u2 - s.u1) * bT[k], s.v1 + (s.v2 - s.v1) * bT[k]);
        }
    }
    // distances from all buildings for which isSource(k) is true
    template <class F> std::vector<float> From(const PlanResult& r, F isSource) {
        std::vector<float> d(nodes.size(), 1e30f);
        using QE = std::pair<float, int>;
        std::priority_queue<QE, std::vector<QE>, std::greater<QE>> q;
        for (size_t k = 0; k < r.buildings.size(); ++k) if (bNode[k] >= 0 && isSource(k) && bOff[k] < d[bNode[k]]) {
            d[bNode[k]] = bOff[k]; q.push({ bOff[k], bNode[k] });
        }
        while (!q.empty()) {
            auto [dist, u] = q.top(); q.pop();
            if (dist > d[u]) continue;
            for (auto& e : adj[u]) if (dist + e.len < d[e.to]) { d[e.to] = dist + e.len; q.push({ d[e.to], e.to }); }
        }
        std::vector<float> out(r.buildings.size(), -1);
        for (size_t k = 0; k < r.buildings.size(); ++k) if (bNode[k] >= 0 && d[bNode[k]] < 1e29f) out[k] = d[bNode[k]] + bOff[k];
        return out;
    }
};
}

float Demand(const BuildingType& t, float perPerson, int k);
// The street round the outline (user, 2026-11-29: "no road round the zone" - it existed for the village layout
// only), shared by every layout: fills r.roads with its legs and corner arcs / crossings, ringLegs with the road as
// built, cuts the main street (at roadV) to end on it, and returns the ring axis (streets inside end on it).
static std::vector<V2> RingRoad(const PlanInput& in, float hw, float roadV, PlanResult& r, std::vector<RoadSeg>& ringLegs) {
    std::vector<V2> lanePoly = in.poly;
    float area2 = 0; size_t n = in.poly.size();
    for (size_t i = 0; i < n; ++i) { const V2& a = in.poly[i]; const V2& b = in.poly[(i + 1) % n]; area2 += a.u * b.v - b.u * a.v; }
    float sgn = area2 > 0 ? 1.0f : -1.0f, inset = hw + 1;
    // A brush / free outline has dozens of short edges; a ring along them was a chain of 12-50 m pieces joined at
    // small kinks, and the game refuses a kink between two pieces (only straight runs, arcs and junctions): 15 of
    // 60 pieces refused in the user's test. The ring follows a simplified outline instead - legs >= 35 m, no
    // corner flatter than ~6 degrees - and every corner gets an arc.
    std::vector<V2> sp = in.poly;
    auto height = [&](size_t i) {
        size_t m = sp.size(); const V2& p0 = sp[(i + m - 1) % m]; const V2& p1 = sp[i]; const V2& p2 = sp[(i + 1) % m];
        float L = std::max(0.01f, hypotf(p2.u - p0.u, p2.v - p0.v));
        return fabsf((p1.u - p0.u) * (p2.v - p0.v) - (p1.v - p0.v) * (p2.u - p0.u)) / L;
    };
    while (sp.size() > 3) {
        size_t m = sp.size(), worst = 0; float wh = 1e9f;
        for (size_t i = 0; i < m; ++i) {
            const V2& p0 = sp[(i + m - 1) % m]; const V2& p1 = sp[i]; const V2& p2 = sp[(i + 1) % m];
            float l1 = hypotf(p1.u - p0.u, p1.v - p0.v), l2 = hypotf(p2.u - p1.u, p2.v - p1.v);
            float h = height(i);
            float t = acosf(std::clamp(((p1.u - p0.u) * (p2.u - p1.u) + (p1.v - p0.v) * (p2.v - p1.v)) / std::max(0.01f, l1 * l2), -1.0f, 1.0f));
            // a vertex goes when it hardly bends the outline, or when one of its legs is short
            float score = (h < 10 || t < 0.1f) ? h : (std::min(l1, l2) < 35 ? 100 + h : 1e9f);
            if (score < wh) { wh = score; worst = i; }
        }
        if (wh >= 1e8f) break;
        sp.erase(sp.begin() + worst);
    }
    if (sp.size() != n) Log("ring road: outline %d points -> %d corners", (int)n, (int)sp.size());
    n = sp.size();
    std::vector<V2> ring(n);
    for (size_t i = 0; i < n; ++i) {
        const V2& p0 = sp[(i + n - 1) % n]; const V2& p1 = sp[i]; const V2& p2 = sp[(i + 1) % n];
        float d1u = p1.u - p0.u, d1v = p1.v - p0.v, l1 = std::max(0.01f, hypotf(d1u, d1v));
        float d2u = p2.u - p1.u, d2v = p2.v - p1.v, l2 = std::max(0.01f, hypotf(d2u, d2v));
        V2 n1{ -d1v / l1 * sgn, d1u / l1 * sgn }, n2{ -d2v / l2 * sgn, d2u / l2 * sgn };   // inward normals
        float dot = n1.u * n2.u + n1.v * n2.v, k = inset / std::max(0.3f, 1 + dot);
        ring[i] = { p1.u + (n1.u + n2.u) * k, p1.v + (n1.v + n2.v) * k };
    }
    // rounded corners: both legs stop r metres short of the corner, an arc piece joins them (the game bends a
    // piece that starts on the end of another to continue its direction - that is the arc). Corners flatter
    // than 25 degrees stay sharp.
    std::vector<V2> a(n), b(n);          // a[i]: where the leg into corner i stops, b[i]: where the leg out of it starts
    std::vector<char> round(n, 0);
    for (size_t i = 0; i < n; ++i) {
        const V2& p0 = ring[(i + n - 1) % n]; const V2& p1 = ring[i]; const V2& p2 = ring[(i + 1) % n];
        float l1 = hypotf(p1.u - p0.u, p1.v - p0.v), l2 = hypotf(p2.u - p1.u, p2.v - p1.v);
        V2 d1{ (p1.u - p0.u) / std::max(0.01f, l1), (p1.v - p0.v) / std::max(0.01f, l1) }, d2{ (p2.u - p1.u) / std::max(0.01f, l2), (p2.v - p1.v) / std::max(0.01f, l2) };
        float turn = acosf(std::clamp(d1.u * d2.u + d1.v * d2.v, -1.0f, 1.0f));
        float rr = std::min({ 18.0f, l1 * 0.4f, l2 * 0.4f });
        round[i] = turn > 0.05f && rr > 4;      // every real corner is an arc: a kink between two pieces is refused
        if (in.ringCorners == 1 && turn > 0.6f) round[i] = 0;   // a crossing with stubs instead (below)
        a[i] = round[i] ? V2{ p1.u - d1.u * rr, p1.v - d1.v * rr } : p1;
        b[i] = round[i] ? V2{ p1.u + d2.u * rr, p1.v + d2.v * rr } : p1;
    }
    for (size_t i = 0; i < n; ++i) {
        size_t j = (i + 1) % n;
        r.roads.push_back({ b[i].u, b[i].v, a[j].u, a[j].v, hw * 2 });                  // the straight leg
        ringLegs.push_back({ b[i].u, b[i].v, a[j].u, a[j].v, hw * 2 });                       // the road as built: straight leg...
        if (round[j]) ringLegs.push_back({ a[j].u, a[j].v, b[j].u, b[j].v, hw * 2 });          // ...and the arc's chord
        if (round[j]) { RoadSeg arc{ a[j].u, a[j].v, b[j].u, b[j].v, hw * 2 }; arc.curve = true; r.roads.push_back(arc); }
    }
    // corners as crossings (user, 2026-11-29: "a junction with stubs sticking out, or a soft corner - a choice"):
    // both streets run 12 m past the corner, the four pieces meet in one node
    if (in.ringCorners == 1)
        for (size_t i = 0; i < n; ++i) {
            if (round[i]) continue;
            const V2& p0 = ring[(i + n - 1) % n]; const V2& p1 = ring[i]; const V2& p2 = ring[(i + 1) % n];
            float l1 = std::max(0.01f, hypotf(p1.u - p0.u, p1.v - p0.v)), l2 = std::max(0.01f, hypotf(p2.u - p1.u, p2.v - p1.v));
            float turn = acosf(std::clamp(((p1.u - p0.u) * (p2.u - p1.u) + (p1.v - p0.v) * (p2.v - p1.v)) / (l1 * l2), -1.0f, 1.0f));
            if (turn <= 0.6f) continue;
            const float stub = 12.0f;
            r.roads.push_back({ p1.u, p1.v, p1.u + (p1.u - p0.u) / l1 * stub, p1.v + (p1.v - p0.v) / l1 * stub, hw * 2 });
            r.roads.push_back({ p1.u, p1.v, p1.u - (p2.u - p1.u) / l2 * stub, p1.v - (p2.v - p1.v) / l2 * stub, hw * 2 });
        }
    lanePoly = ring;
    // the main street (laid before) must end on the ring, not 5 m past it: that stub was merged away and the
    // ring and the lanes then ended mid-way on the main street - refused (v0.49.0 log)
    for (auto& rd : r.roads) {
        if (rd.curve || fabsf(rd.v1 - roadV) > 0.5f || fabsf(rd.v2 - roadV) > 0.5f) continue;
        float L2, R2;
        if (!PolyScan(lanePoly, roadV, L2, R2)) continue;
        float a = std::max(std::min(rd.u1, rd.u2), L2), b = std::min(std::max(rd.u1, rd.u2), R2);
        if (b - a > 1) { rd.u1 = a; rd.u2 = b; }
    }
    r.roads.erase(std::remove_if(r.roads.begin(), r.roads.end(), [&](const RoadSeg& rd) {
        return !rd.curve && fabsf(rd.v1 - roadV) < 0.5f && fabsf(rd.u2 - rd.u1) < 1; }), r.roads.end());
    return lanePoly;
}

// Streets inside meeting the ring: a clean T stays, a sharp angle or a meeting near an arc stops 15 m short, a
// street running along the ring is dropped.
static void RingJunctions(PlanResult& r, const std::vector<RoadSeg>& ringLegs, float hw) {
    // A street meeting the ring at a sharp angle (< 45 deg) is refused by the game (in-game selftest 5: a lane ran into
    // the ring at ~25 deg and was refused together with the rest of its run). Such a street stops 15 m short of the
    // ring instead; one meeting it near an arc (within 20 m of its ends) stops short too.
    for (auto& rd : r.roads) {
        if (rd.curve || ringLegs.empty()) continue;
        bool isRing = false;     // a ring piece lies on a ring edge with both ends
        for (auto& lg : ringLegs) {
            float du = lg.u2 - lg.u1, dv = lg.v2 - lg.v1, l2 = std::max(1e-4f, du * du + dv * dv);
            auto off = [&](float pu, float pv) { float t = std::clamp(((pu - lg.u1) * du + (pv - lg.v1) * dv) / l2, 0.0f, 1.0f); return hypotf(lg.u1 + du * t - pu, lg.v1 + dv * t - pv); };
            if (off(rd.u1, rd.v1) < 0.5f && off(rd.u2, rd.v2) < 0.5f) isRing = true;
        }
        if (isRing) continue;
        for (int e = 0; e < 2 && rd.width > 0; ++e) {
            float pu = e ? rd.u2 : rd.u1, pv = e ? rd.v2 : rd.v1;
            for (auto& lg : ringLegs) {
                float du = lg.u2 - lg.u1, dv = lg.v2 - lg.v1, l2 = du * du + dv * dv;
                if (l2 < 1) continue;
                float t = std::clamp(((pu - lg.u1) * du + (pv - lg.v1) * dv) / l2, 0.0f, 1.0f);
                // near the ring as built (in game: a street ending 6 m off the ring, inside its carriageway at an arc,
                // and a street running 6 m beside it were refused on clear ground)
                if (hypotf(lg.u1 + du * t - pu, lg.v1 + dv * t - pv) > hw * 2 + 4) continue;
                float ru = rd.u2 - rd.u1, rv = rd.v2 - rd.v1, rl = hypotf(ru, rv), ll = sqrtf(l2);
                float sn = fabsf(ru * dv - rv * du) / std::max(0.01f, rl * ll);
                float fromEnd = std::min(t, 1 - t) * ll;
                if (sn >= 0.7f && fromEnd >= 12 && hypotf(lg.u1 + du * t - pu, lg.v1 + dv * t - pv) < 1.5f) break;   // a clean T on a straight leg
                if (sn < 0.5f) {                  // nearly along the ring (< 30 deg): the street duplicates it - dropped
                    Log("ring road: street u %.0f v %.0f - u %.0f v %.0f runs along the ring (%.0f deg), dropped", rd.u1, rd.v1, rd.u2, rd.v2, asinf(sn) * 57.3f);
                    rd.width = -1; break;
                }
                if (rl < 35) break;               // too short to pull back: leave it
                float k = 15.0f / rl;
                if (e) { rd.u2 -= ru * k; rd.v2 -= rv * k; } else { rd.u1 += ru * k; rd.v1 += rv * k; }
                Log("ring road: street end at u %.0f v %.0f meets the ring at %.0f deg%s, stopped 15 m short", pu, pv,
                    asinf(std::min(1.0f, sn)) * 57.3f, fromEnd < 12 ? " next to an arc" : "");
                break;
            }
        }
    }
    r.roads.erase(std::remove_if(r.roads.begin(), r.roads.end(), [](const RoadSeg& x) { return x.width < 0; }), r.roads.end());
}

// A ring road along any outline (parks, ready-made sets): legs and corner arcs, and its axis.
std::vector<RoadSeg> RingRoadAlong(const std::vector<V2>& poly, float hw, std::vector<V2>* axis) {
    PlanInput in; in.poly = poly; in.ringCorners = 0;
    PlanResult r; std::vector<RoadSeg> legs;
    std::vector<V2> ax = RingRoad(in, hw, -1e9f, r, legs);
    if (axis) *axis = ax;
    return r.roads;
}

static int NormIndex(const char* cat) {
    std::string c = cat ? cat : "";
    return c == "SHOP" ? 0 : c == "KINDERGARTEN" ? 1 : c == "SCHOOL" ? 2 : -1;
}
// The building of a kind with a walking norm sized to `need` places (user, 2026-11-29: "there are bigger kindergartens
// and schools - pick them yourself, not hundreds of small ones but 2 or 4"): from the district's set of that kind (the
// rule's pool, else its one type), the smallest that holds `need`, else the biggest. Places = workers x serve.
static int PickNormType(const PlanInput& in, const char* cat, float need) {
    const auto& all = catalog::All();
    std::vector<int> pool;
    if (in.services) for (auto& s : *in.services) {
        if (!s.enabled || std::string(s.category) != cat) continue;
        std::string ids = s.pool ? s.pool : "";
        if (s.visitShare > 0) {
            for (size_t i = 0; i < all.size(); ++i) {
                if (all[i].category != cat || all[i].workers * all[i].serve <= 0 || !all[i].inMenu) continue;
                if (!ids.empty() && ("," + ids + ",").find("," + all[i].id + ",") == std::string::npos) continue;
                pool.push_back((int)i);
            }
        }
        if (pool.empty() && s.typeIndex >= 0) pool.push_back(s.typeIndex);
    }
    auto cp = [&](int t) { return (float)all[t].workers * all[t].serve; };
    int pick = -1;
    for (int t : pool) if (cp(t) >= need && (pick < 0 || cp(t) < cp(pick) || (cp(t) == cp(pick) && all[t].sx * all[t].sz < all[pick].sx * all[pick].sz))) pick = t;
    if (pick < 0) for (int t : pool) if (pick < 0 || cp(t) > cp(pick)) pick = t;
    return pick;
}
// a town-wide service (no walking norm, not sized by visitors) the district has less than half the residents for
static bool CityLevel(const ServiceRule& s, int residents) { return s.visitShare <= 0 && NormIndex(s.category) < 0 && residents * 2 < s.perResidents; }
PlanResult MakePlanImpl(const PlanInput& in, const std::vector<V2>* sites) {
    DIAG_SCOPE("plan.MakePlanImpl");
    PlanResult r;
    const auto& all = catalog::All();
    if (in.poly.size() < 3 || in.houseTypes.empty()) return r;

    float minU = 1e9f, maxU = -1e9f, minV = 1e9f, maxV = -1e9f;
    for (auto& p : in.poly) { minU = std::min(minU, p.u); maxU = std::max(maxU, p.u); minV = std::min(minV, p.v); maxV = std::max(maxV, p.v); }
    if (maxU - minU < 20 || maxV - minV < 20) return r;

    const float margin = 5.0f, band = std::clamp(in.band, 4.0f, 12.0f), gap = in.gap;
    float corridor = 6.5f;      // half of the free passage kept for the footpath that joins the rows to the street
    const float crossU = (minU + maxU) / 2;

    // what to build: services first (they end up next to the street), then houses round-robin
    std::vector<Item> items;
    if (in.services) for (auto& s : *in.services) {
        if (!s.enabled || s.typeIndex < 0) continue;
        // as many as the district's real number of residents asks for (with "fill the whole area" that is what
        // fits, not the number typed in)
        int base = in.servicePop > 0 ? in.servicePop : in.population;
        if (in.localOnly && CityLevel(s, base)) continue;
        if (s.visitShare > 0) {
            // places needed at once; the pool's types by capacity: the biggest one not more than 25 % above what is
            // still missing, else the smallest that covers it
            std::vector<int> pool;
            std::string ids = s.pool ? s.pool : "";
            for (size_t i = 0; i < all.size(); ++i) {
                const BuildingType& t = all[i];
                if (t.category != s.category || t.workers * t.serve <= 0) continue;
                if (!ids.empty() && ("," + ids + ",").find("," + t.id + ",") == std::string::npos) continue;
                pool.push_back((int)i);
            }
            if (!pool.empty()) {
                float need = base * s.visitShare;
                std::string got;
                // a kind with a walking norm gets at least as many buildings as its radius needs to cover the area
                // (user, 2026-11-29: "norms and stops" - 132 ha for 20 000 had 4 big kindergartens, 210 houses past
                // 350 m): ~1.4 R^2 of district each (the walking diamond 2 R^2 with overlap); each sized to its share
                if (int ni = NormIndex(s.category); ni >= 0 && need > 0.5f) {
                    float pa = 0; for (size_t q = 0; q < in.poly.size(); ++q) { const V2 &x = in.poly[q], &y = in.poly[(q + 1) % in.poly.size()]; pa += x.u * y.v - y.u * x.v; }
                    const float Rn = NormRadius(s.category);
                    int minN = (int)ceilf(fabsf(pa) / 2 / (1.4f * Rn * Rn));
                    if (minN > 1) {
                        int t = PickNormType(in, s.category, need / minN);
                        if (t >= 0) {
                            for (int e = 0; e < minN; ++e) { items.push_back(MakeItem(t)); got += " " + all[t].id; }
                            need -= (float)minN * all[t].workers * all[t].serve;
                        }
                    }
                }
                for (int guard = 0; need > 0.5f && guard < 20; ++guard) {
                    int pick = -1;
                    auto cp = [&](int t) { return (float)all[t].workers * all[t].serve; };
                    auto area = [&](int t) { return all[t].sx * all[t].sz; };   // equal capacity: the smaller lot (kino_druzba 26x41 m, not kino 37x55)
                    for (int t : pool) { float c = cp(t); if (c <= need * 1.25f && (pick < 0 || c > cp(pick) || (c == cp(pick) && area(t) < area(pick)))) pick = t; }
                    if (pick < 0) for (int t : pool) { float c = cp(t); if (pick < 0 || c < cp(pick) || (c == cp(pick) && area(t) < area(pick))) pick = t; }
                    items.push_back(MakeItem(pick));
                    need -= (float)all[pick].workers * all[pick].serve;
                    got += " " + all[pick].id;
                }
                // more shops when houses at the edge are past the walking norm (user, 2026-11-29: "people cannot reach
                // the shop from the edge of the district - too far"): the smallest full-assortment shop, spread later
                // over the blocks like the others
                // (kindergartens and schools the same way: their norms are 350 / 500 m)
                if (int ni = NormIndex(s.category); ni >= 0 && in.extraNorm[ni] > 0) {
                    int small = PickNormType(in, s.category, in.extraNeed[ni]);
                    if (small < 0) for (int t : pool) if (small < 0 || all[t].sx * all[t].sz < all[small].sx * all[small].sz) small = t;
                    for (int e = 0; e < in.extraNorm[ni] && small >= 0; ++e) { items.push_back(MakeItem(small)); got += " +" + all[small].id; }
                }
                Log("plan: %s for %d residents (%.0f places at once):%s", s.category, base, base * s.visitShare, got.c_str());
                continue;
            }
        }
        int n = (int)ceilf((float)base / (float)std::max(1, s.perResidents));
        if (NormIndex(s.category) >= 0) {       // one type only: at least as many as the norm radius needs for the area (as above)
            float pa = 0; for (size_t q = 0; q < in.poly.size(); ++q) { const V2 &x = in.poly[q], &y = in.poly[(q + 1) % in.poly.size()]; pa += x.u * y.v - y.u * x.v; }
            const float Rn = NormRadius(s.category);
            n = std::max(n, (int)ceilf(fabsf(pa) / 2 / (1.4f * Rn * Rn)));
        }
        for (int i = 0; i < std::max(std::max(1, s.minCount), n); ++i) items.push_back(MakeItem(s.typeIndex));
        if (int ni = NormIndex(s.category); ni >= 0) for (int e = 0; e < in.extraNorm[ni]; ++e) items.push_back(MakeItem(s.typeIndex));
    }
    int cap = 0;
    // houses in the requested proportion: each time take the type that is furthest behind its share
    std::vector<int> made(in.houseTypes.size(), 0);
    std::vector<float> share(in.houseTypes.size(), 1.0f);
    float wsum = 0;
    for (size_t k = 0; k < share.size(); ++k) { if (k < in.houseWeights.size()) share[k] = std::max(0.0f, in.houseWeights[k]); wsum += share[k]; }
    for (auto& w : share) w = wsum > 0 ? w / wsum : 1.0f / share.size();
    for (size_t i = 0; (in.fillAll || cap < in.population) && i < 5000; ++i) {
        int pick = -1; float bestD = -1e9f;
        for (size_t k = 0; k < share.size(); ++k) {
            if (all[in.houseTypes[k]].capacity <= 0 || share[k] <= 0) continue;
            float d = share[k] * (float)(i + 1) - (float)made[k];
            if (d > bestD) { bestD = d; pick = (int)k; }
        }
        if (pick < 0) break;
        int t = in.houseTypes[pick]; ++made[pick];
        items.push_back(MakeItem(t));
        cap += all[t].capacity;
    }

    // the street
    float roadHalf = in.roadType == 0 ? 0.0f : in.roadType == 1 ? 4.0f : 9.0f;
    float roadV = std::clamp(in.roadV, minV + roadHalf + 2, maxV - roadHalf - 2);
    float roadBand = 0;
    if (roadHalf > 0) {
        float L, R;
        if (PolyScan(in.poly, roadV, L, R) && R - L > 30) {
            std::vector<float> su0 = in.stopsU;
            if (in.stopsAllStreets && in.layout == 1 && in.stopType >= 0) {
                // microdistricts: stop columns every walking radius along the whole main street (the player's stops
                // stay; a column within 60 m of one is left to it) - the streets along it take the same columns
                const float w = R - L - 40; const int nc = std::max(1, (int)ceilf(w / std::max(150.0f, in.walkRadius)));
                for (int c = 0; c < nc; ++c) {
                    float u = L + 20 + w * (c + 0.5f) / nc; bool have = false;
                    for (float s0 : in.stopsU) if (fabsf(s0 - u) < 60) have = true;
                    if (!have) su0.push_back(u);
                }
                std::sort(su0.begin(), su0.end());
            }
            for (float su : su0) r.stops.push_back({ std::clamp(su, L + 20, R - 20), roadV });
            roadBand = roadHalf + 6;
            // Stops are pass-through buildings: the road runs through them (two ROAD_ALLOWPASS connections on the
            // model's X axis), the shelters stand beside it. The stop sits on the street axis, the street and the
            // pavements are cut where it stands, and its own footpath entrances are linked like any building's.
            std::vector<std::pair<float, float>> roadGap, walkGap;
            if (in.stopType >= 0) {
                const BuildingType& st = all[in.stopType];
                float hl = 0;
                for (auto& c : st.conns) if (c.kind == 1) hl = std::max(hl, fabsf(c.x));
                if (hl < 5) hl = st.sx / 2;
                for (auto& sp : r.stops) {
                    if (in.crossRoad && fabsf(sp.u - crossU) < hl + 14) sp.u = std::min(R - hl - 2, crossU + hl + 14);   // not on the crossroads
                    Placed pb{ in.stopType, sp.u + st.cx, roadV + st.cz, st.sx, st.sz, false };
                    pb.rot = 0; pb.ou = sp.u; pb.ov = roadV; pb.stop = true;
                    r.buildings.push_back(pb);
                    roadGap.push_back({ sp.u - hl, sp.u + hl });
                    walkGap.push_back({ sp.u + st.cx - st.sx / 2 - 1, sp.u + st.cx + st.sx / 2 + 1 });
                }
                roadBand = std::max(roadBand, st.sz / 2 + fabsf(st.cz) + 1.5f);
            }
            auto cutLine = [](float a, float b, std::vector<std::pair<float, float>> gaps, std::vector<std::pair<float, float>>& out) {
                std::sort(gaps.begin(), gaps.end());
                float u = a;
                for (auto& g : gaps) { if (g.first > u + 1) out.push_back({ u, std::min(g.first, b) }); u = std::max(u, g.second); }
                if (b > u + 1) out.push_back({ u, b });
            };
            std::vector<std::pair<float, float>> pieces;
            cutLine(L, R, roadGap, pieces);
            for (auto& pc : pieces) r.roads.push_back({ pc.first, roadV, pc.second, roadV, roadHalf * 2 });
            pieces.clear(); cutLine(L, R, walkGap, pieces);
            for (auto& pc : pieces) {                                                     // pavements
                r.paths.push_back({ pc.first, roadV - roadHalf - 2, pc.second, roadV - roadHalf - 2 });
                r.paths.push_back({ pc.first, roadV + roadHalf + 2, pc.second, roadV + roadHalf + 2 });
            }
        } else roadHalf = 0;
    }
    float spineU = r.stops.empty() ? (minU + maxU) / 2 : r.stops[0].u;
    if (in.crossRoad && roadHalf > 0) { spineU = crossU; corridor = roadHalf + 4.0f; }   // the cross street runs in the spine

    auto heightRange = [&](float cu, float cv, float w, float d) {
        if (!in.height) return 0.0f;
        float lo = 1e9f, hi = -1e9f;
        const float pu[5] = { -0.5f, 0.5f, 0.5f, -0.5f, 0 }, pv[5] = { -0.5f, -0.5f, 0.5f, 0.5f, 0 };
        for (int k = 0; k < 5; ++k) { float h = in.height(cu + pu[k] * w, cv + pv[k] * d); lo = std::min(lo, h); hi = std::max(hi, h); }
        return hi - lo;
    };

    // existing buildings: sample the footprint plus a 4 m margin on a grid of about 6 m
    auto busy = [&](float cu, float cv, float w, float d) {
        if (!in.occupied) return false;
        float W = w + 8, D = d + 8;
        int nu = std::max(2, (int)(W / 6) + 1), nv = std::max(2, (int)(D / 6) + 1);
        for (int a = 0; a <= nu; ++a) for (int b = 0; b <= nv; ++b)
            if (in.occupied(cu - W / 2 + W * a / nu, cv - D / 2 + D * b / nv)) return true;
        return false;
    };

    // utility buildings: [network][0] = the node that serves houses in its radius, [1] = switch (pipes) / transformer (power)
    int utilType[4][2] = { { -1, -1 }, { -1, -1 }, { -1, -1 }, { -1, -1 } };
    {
        static const char* const ids[4][2] = { { "water_substation", "water_switch" }, { "sewage_substation", "sewage_switch" },
                                               { "heating_endstation_small", "heating_pumpingstation_small" }, { "eletric_substation", "eletric_transformator" } };
        for (size_t t = 0; t < all.size(); ++t) for (int k = 0; k < 4; ++k) for (int j = 0; j < 2; ++j) if (all[t].id == ids[k][j]) utilType[k][j] = (int)t;
    }
    // a transformer feeds as many substations as it has outputs (4 on eletric_transformator); one per 6 left the 5th and
    // 6th without a wire (user, 2026-11-18)
    int trafoOuts = 4;
    if (utilType[3][1] >= 0) { int c = 0; for (auto& cn : all[utilType[3][1]].conns) if (cn.kind == 9) ++c; if (c > 0) trafoOuts = c; }
    struct Pend { Item it; signed char net, role; short grp; };
    std::deque<Pend> pending, queued;   // utility buildings waiting for the next free spot in a row / for the building that asked for them
    std::vector<char> siteDone[4];
    if (sites) for (int k = 0; k < 4; ++k) siteDone[k].assign(sites[k].size(), 0);
    int utilGrp[4] = {};

    if (in.layout == 2) {
        // ===== Village / suburb =====
        // Parallel streets one "two lots deep" apart, cross streets every streetSpacing; every street is lined on both
        // sides with buildings facing it (front yard, entrance link straight to the street). Utility nodes go to their
        // chosen spots, services to the lot farthest from any other of the same kind (even coverage, the first one
        // next to the stop), houses fill the remaining lots street by street from the main street outwards.
        const float hw = roadHalf > 0 ? roadHalf : 1.5f;          // no street: footpath lanes instead
        const float front = kApron + 1.5f, back = 3.0f;         // front yard (the game keeps ~9 m before an entrance free; links shorter than ~5 m are refused), half the back yard
        std::vector<Item> houses, svcs;
        for (auto& it : items) (all[it.type].category == "LIVING" ? houses : svcs).push_back(it);
        SeedShuffle(houses, in.seed, 1); SeedShuffle(svcs, in.seed, 2);
        // bigger houses on the streets nearest the centre, the small ones further out (lanes go from the main street)
        std::stable_sort(houses.begin(), houses.end(), [&](const Item& x, const Item& y) { return all[x.type].capacity > all[y.type].capacity; });
        float maxD0 = 8;
        for (auto& h : houses) maxD0 = std::max(maxD0, h.d - kApron);
        // courtyard blocks: the streets stand further apart, two more rows face a footpath in the middle of the block
        const float P = 2 * (front + maxD0 + back) + 2 * hw + (in.courtyards ? 2 * (maxD0 + kApron + 2) + 6 : 0.0f);
        const float crossSp = std::clamp(in.streetSpacing > 0 ? in.streetSpacing : 200.0f, 100.0f, 400.0f);
        // optional street round the outline: its axis runs hw + 1 m inside the edge; the lanes stop at it
        std::vector<V2> lanePoly = in.poly;
        std::vector<RoadSeg> ringLegs;          // the ring road's pieces (for the junction angle check below)
        if (in.ringRoad && roadHalf > 0 && in.poly.size() >= 3) lanePoly = RingRoad(in, hw, roadV, r, ringLegs);
        // Service rows (user, 2026-11-29: "village service row"): rows sized for cottages (8 m deep) held no shop,
        // kindergarten or school - 3 of 5 shops found no lot. The gaps by the main street and then about every 380 m
        // are made deeper by what the deepest of those needs (its driveway yard included); the other rows stay shallow.
        float svcD = 0;
        for (auto& sv : svcs) if (NormRadius(all[sv.type].category) > 0) svcD = std::max(svcD, sv.d - kApron + 5.0f);
        const float Pdeep = in.noServiceRows ? P : std::min(2 * P, P + std::max(0.0f, svcD - maxD0));
        const int every = std::max(1, (int)(380.0f / P));
        std::vector<float> hvs{ roadV };
        {   float v = roadV; for (int k = 0; ; ++k) { v += (k % every == 0) ? Pdeep : P; if (v >= maxV - front - 4) break; hvs.push_back(v); } }
        {   float v = roadV; for (int k = 0; ; ++k) { v -= (k % every == 0) ? Pdeep : P; if (v <= minV + front + 4) break; hvs.push_back(v); } }
        if (Pdeep > P + 1) Log("plan: village service rows %.0f m deep every %d rows (others %.0f m)", Pdeep, every, P);
        std::vector<float> vus;
        for (float u = crossU; u < maxU - 30; u += crossSp) vus.push_back(u);
        for (float u = crossU - crossSp; u > minU + 30; u -= crossSp) vus.push_back(u);
        for (auto& x : vus) for (auto& st : r.stops) if (fabsf(x - st.u) < 35) x = st.u + (x >= st.u ? 35.0f : -35.0f);
        struct Lane { float v, L, R; };
        std::vector<Lane> lanes;
        for (float v : hvs) {
            float L, R;
            if (!PolyScan(lanePoly, v, L, R) || R - L < 30) continue;
            lanes.push_back({ v, L, R });
            if (v == roadV && roadHalf > 0) continue;            // the main street is already there
            if (roadHalf > 0) r.roads.push_back({ L, v, R, v, hw * 2 });
            else r.paths.push_back({ L, v, R, v });
            if (roadHalf > 0) { r.paths.push_back({ L, v - hw - 2, R, v - hw - 2 }); r.paths.push_back({ L, v + hw + 2, R, v + hw + 2 }); }
        }
        if (roadHalf == 0 && !lanes.empty()) {                   // the main lane too when there is no street at all
            bool have = false; for (auto& p : r.paths) if (fabsf(p.v1 - roadV) < 0.5f && fabsf(p.v2 - roadV) < 0.5f) have = true;
            float L, R; if (!have && PolyScan(in.poly, roadV, L, R)) r.paths.push_back({ L, roadV, R, roadV });
        }
        {   std::vector<V2> tp; for (auto& q : lanePoly) tp.push_back({ q.v, q.u });
            for (float u : vus) {
                float B, T;
                if (!PolyScan(tp, u, B, T) || T - B < 30) continue;
                std::vector<float> cuts{ B };
                for (auto& ln : lanes) if (ln.v > B + 5 && ln.v < T - 5 && u > ln.L && u < ln.R) cuts.push_back(ln.v);
                cuts.push_back(T); std::sort(cuts.begin(), cuts.end());
                for (size_t k = 0; k + 1 < cuts.size(); ++k) if (cuts[k + 1] - cuts[k] > 12) {
                    if (roadHalf > 0) r.roads.push_back({ u, cuts[k], u, cuts[k + 1], hw * 2 });
                    else r.paths.push_back({ u, cuts[k], u, cuts[k + 1] });
                }
                if (roadHalf > 0) { r.paths.push_back({ u - hw - 2, B, u - hw - 2, T }); r.paths.push_back({ u + hw + 2, B, u + hw + 2, T }); }
            }
        }
        RingJunctions(r, ringLegs, hw);
        std::sort(lanes.begin(), lanes.end(), [&](const Lane& a, const Lane& b) { return fabsf(a.v - roadV) < fabsf(b.v - roadV); });
        // Stops spread over the whole area, not in a row on the main street: greedy cover of the area (points every
        // 25 m) within the walking radius; each stop goes on the street and spot that covers most still-uncovered
        // ground, away from crossroads. The stop stands on the street axis and the street is cut where it stands.
        if (in.autoStops && in.stopType >= 0 && roadHalf > 0) {
            const BuildingType& st = all[in.stopType];
            float hl = 0;
            for (auto& c : st.conns) if (c.kind == 1) hl = std::max(hl, fabsf(c.x));
            if (hl < 5) hl = st.sx / 2;
            // sample grids grow with the area (a 2 x 2 km district: 6000 points x 3000 spots x 16 stops took ~10 s per
            // round and 9 rounds froze the game, 2026-11-29): at most ~2000 points and ~800 candidate spots
            const float ptStep = std::max(25.0f, sqrtf((maxU - minU) * (maxV - minV) / 2000.0f));
            std::vector<V2> pts;
            for (float v = minV + 12; v < maxV; v += ptStep) for (float u = minU + 12; u < maxU; u += ptStep) if (PolyContains(in.poly, u, v)) pts.push_back({ u, v });
            const float R = in.walkRadius * in.stopCover;   // spare for the walk along streets, not straight
            // candidate spots: on every lane, away from crossroads
            struct Cand { int lane; float u; };
            std::vector<Cand> cands;
            float laneTot = 0; for (auto& ln : lanes) laneTot += std::max(0.0f, ln.R - ln.L);
            const float cStep = std::max(20.0f, laneTot / 800.0f);
            for (size_t li = 0; li < lanes.size(); ++li) {
                const Lane& ln = lanes[li];
                for (float u = ln.L + hl + 20; u < ln.R - hl - 20; u += cStep) {
                    bool nearCross = false;
                    for (float x : vus) if (fabsf(u - x) < hl + 16) nearCross = true;
                    if (!nearCross) cands.push_back({ (int)li, u });
                }
            }
            auto cv = [&](int c) { return V2{ cands[c].u, lanes[cands[c].lane].v }; };
            auto tooClose = [&](int c, const std::vector<int>& chosen, int skip) {
                for (size_t k = 0; k < chosen.size(); ++k) if ((int)k != skip) {
                    V2 a = cv(c), b = cv(chosen[k]);
                    // stops at least a walking radius apart, each serving its own part (user, 2026-11-29: two stops side
                    // by side on one street - was 2 * stop half length + 20 m)
                    if (hypotf(a.u - b.u, a.v - b.v) < std::max(2 * hl + 20, R)) return true;
                }
                return false;
            };
            // score of a set: covered points first, then the walk (sum of the distances to the nearest stop)
            auto score = [&](const std::vector<int>& chosen) {
                double covered = 0, walk = 0;
                for (auto& p : pts) {
                    float d = 1e9f;
                    for (int c : chosen) { V2 q = cv(c); d = std::min(d, hypotf(p.u - q.u, p.v - q.v)); }
                    if (d <= R) covered += 1;
                    walk += std::min(d, 3 * R);
                }
                return covered * 1e7 - walk;
            };
            // the same score with one more stop c, given each point's distance to the stops already counted (dBase):
            // O(points) per candidate instead of O(points x stops)
            auto scoreWith = [&](const std::vector<float>& dBase, int c) {
                double covered = 0, walk = 0; V2 q = cv(c);
                for (size_t k = 0; k < pts.size(); ++k) {
                    float d = std::min(dBase[k], hypotf(pts[k].u - q.u, pts[k].v - q.v));
                    if (d <= R) covered += 1;
                    walk += std::min(d, 3 * R);
                }
                return covered * 1e7 - walk;
            };
            auto nearestExcept = [&](const std::vector<int>& chosen, int skip) {
                std::vector<float> d(pts.size(), 1e9f);
                for (size_t k = 0; k < chosen.size(); ++k) if ((int)k != skip) { V2 q = cv(chosen[k]); for (size_t j = 0; j < pts.size(); ++j) d[j] = std::min(d[j], hypotf(pts[j].u - q.u, pts[j].v - q.v)); }
                return d;
            };
            // 1) greedy: add stops while they cover new ground (as before)
            std::vector<int> chosen;
            for (int it = 0; it < 16 && !cands.empty(); ++it) {
                std::vector<float> dB = nearestExcept(chosen, -1);
                double base = score(chosen), bestS = base; int bestC = -1;
                for (size_t c = 0; c < cands.size(); ++c) {
                    if (tooClose((int)c, chosen, -1)) continue;
                    double sc = scoreWith(dB, (int)c);
                    if (sc > bestS + 5e6) { bestS = sc; bestC = (int)c; }      // must cover at least one new point
                }
                if (bestC < 0) break;
                chosen.push_back(bestC);
            }
            // 2) the greedy set keeps its first stop in the middle and squeezes the next ones beside it: every stop is moved
            //    in turn to the spot that is best with the others where they are, until nothing moves - the stops share the
            //    area (user report 2026-11-28)
            for (int pass = 0; pass < 6 && chosen.size() > 1; ++pass) {
                bool moved = false;
                for (size_t i = 0; i < chosen.size(); ++i) {
                    double bestS = score(chosen); int bestC = chosen[i];
                    std::vector<float> dX = nearestExcept(chosen, (int)i);
                    for (size_t c = 0; c < cands.size(); ++c) {
                        if ((int)c == chosen[i] || tooClose((int)c, chosen, (int)i)) continue;
                        double sc = scoreWith(dX, (int)c);
                        if (sc > bestS + 1) { bestS = sc; bestC = (int)c; }
                    }
                    if (bestC != chosen[i]) { chosen[i] = bestC; moved = true; }
                }
                if (!moved) break;
            }
            for (int c : chosen) {
                const Lane* bl = &lanes[cands[c].lane]; float bu = cands[c].u;
                Placed pb{ in.stopType, bu + st.cx, bl->v + st.cz, st.sx, st.sz, false };
                pb.rot = 0; pb.ou = bu; pb.ov = bl->v; pb.stop = true;
                r.buildings.push_back(pb);
                r.stops.push_back({ bu, bl->v });
                Log("auto stop at u %.0f v %.0f, street cut %.0f..%.0f", bu, bl->v, bu - hl, bu + hl);
                std::vector<RoadSeg> cut;           // the street is cut where the stop stands
                for (auto& rd : r.roads) {
                    bool here = fabsf(rd.v1 - bl->v) < 0.5f && fabsf(rd.v2 - bl->v) < 0.5f && bu > std::min(rd.u1, rd.u2) && bu < std::max(rd.u1, rd.u2);
                    if (!here) { cut.push_back(rd); continue; }
                    float a = std::min(rd.u1, rd.u2), b = std::max(rd.u1, rd.u2);
                    if (bu - hl - a > 10) cut.push_back({ a, rd.v1, bu - hl, rd.v1, rd.width });
                    if (b - bu - hl > 10) cut.push_back({ bu + hl, rd.v1, b, rd.v1, rd.width });
                }
                r.roads.swap(cut);
            }
            Log("auto stops: %d placed after relocation", (int)chosen.size());
        }
        if (in.fillAll && in.houseTypes.size() > 1) {
            // "build up everything": the queue of houses is sized to the street frontage, in the requested shares,
            // biggest first - so the big ones line the central streets and the small ones the outer ones
            float wsum = 0, front = 0, len = 0;
            std::vector<float> sh(in.houseTypes.size(), 1.0f);
            for (size_t k = 0; k < sh.size(); ++k) { if (k < in.houseWeights.size()) sh[k] = std::max(0.0f, in.houseWeights[k]); wsum += sh[k]; }
            for (size_t k = 0; k < sh.size(); ++k) { sh[k] = wsum > 0 ? sh[k] / wsum : 1.0f / sh.size(); front += sh[k] * (MakeItem(in.houseTypes[k]).w - kSide + std::max(gap, 2.0f)); }
            for (auto& ln : lanes) len += 2 * (ln.R - ln.L);
            int n = (int)(len / std::max(4.0f, front) * 0.9f) + 2;   // corners and cross streets eat ~10 %
            houses.clear();
            for (size_t k = 0; k < sh.size(); ++k) for (int c = 0; c < (int)ceilf(n * sh[k]); ++c) houses.push_back(MakeItem(in.houseTypes[k]));
            SeedShuffle(houses, in.seed, 3);
            std::stable_sort(houses.begin(), houses.end(), [&](const Item& x, const Item& y) { return all[x.type].capacity > all[y.type].capacity; });
        }
        auto inside = [&](float cu, float cv, float w, float d) {
            return PolyContains(in.poly, cu - w / 2, cv - d / 2) && PolyContains(in.poly, cu + w / 2, cv - d / 2) &&
                   PolyContains(in.poly, cu - w / 2, cv + d / 2) && PolyContains(in.poly, cu + w / 2, cv + d / 2);
        };
        auto overlaps = [&](float cu, float cv, float w, float d) {
            for (auto& b : r.buildings)
                if (fabsf(cu - b.u) < (w + b.w) / 2 + kSide && fabsf(cv - b.v) < (d + b.d) / 2 + kSide) return true;
            for (auto& rd : r.roads) {      // distance from the footprint to the road's axis (roads may run slanted)
                float m = rd.width / 2 + 1;
                if (cu + w / 2 + m < std::min(rd.u1, rd.u2) || cu - w / 2 - m > std::max(rd.u1, rd.u2) ||
                    cv + d / 2 + m < std::min(rd.v1, rd.v2) || cv - d / 2 - m > std::max(rd.v1, rd.v2)) continue;   // quick reject (this test ran thousands of times per plan)
                float len = hypotf(rd.u2 - rd.u1, rd.v2 - rd.v1);
                int n = std::max(1, (int)(len / 2));
                for (int k = 0; k <= n; ++k) {
                    float pu = rd.u1 + (rd.u2 - rd.u1) * k / n, pv = rd.v1 + (rd.v2 - rd.v1) * k / n;
                    if (fabsf(pu - cu) < w / 2 + m && fabsf(pv - cv) < d / 2 + m) return true;
                }
            }
            return false;
        };
        // one building on lane ln, side +1 (north of the street, entrance facing -v) or -1, its middle at u
        auto tryAt = [&](const Item& it, const Lane& ln, int side, float u, int net, int role, int grp, bool commit) {
            float w0 = it.w - kSide, d0 = it.d - kApron;
            int roadRot = -1;
            if (all[it.type].needsRoad) {          // the road connection looks at the street (driveway = short stub)
                for (auto& c : all[it.type].conns) if (c.kind == 1) {
                    float l = hypotf(c.dx, c.dz);
                    for (int rr = 0; rr < 4 && l > 0.01f; ++rr) if (Turn(rr, c.dx, c.dz).v * -side > 0.7f * l) { roadRot = rr; break; }
                    break;
                }
                if (roadRot >= 0) { const BuildingType& bt = all[it.type]; w0 = (roadRot & 1) ? bt.sz : bt.sx; d0 = (roadRot & 1) ? bt.sx : bt.sz;
                    w0 += 10.0f + (it.w - kSide - std::min(it.w - kSide, (it.rotated ? bt.sz : bt.sx)));   // 5 m free beside it for the driveway (plan: kiosk / pub / parking squeezed by neighbours got none); keeps any extra room asked (power)
                }
            }
            // a building with a road exit stands 5 m further back: its driveway to the street is then >= 12 m long (the game
            // refuses roads under ~10 m; 9 m driveways came out slanted into junctions or were refused)
            const float yardX = (roadRot >= 0) ? 5.0f : 0.0f;
            float cv = ln.v + side * (hw + front + yardX + d0 / 2);
            if (u - w0 / 2 < ln.L + margin || u + w0 / 2 > ln.R - margin) return false;
            if (!inside(u, cv, w0, d0) || overlaps(u, cv, w0, d0) || busy(u, cv, w0, d0) || heightRange(u, cv, w0, d0) > in.maxDiff) return false;
            // keep clear of a stop's bays on this street: a building there got no footpath the game would take (the
            // crossing hit the bay's node, a path to the stop's exit crossed the bay - in-game 2026-11-29)
            // only the bay ends: the whole stop length left empty lots the user could build on (2026-11-29)
            for (auto& sb : r.buildings) if (sb.stop && fabsf(sb.v - ln.v) < 1.0f)
                for (float endU : { sb.u - sb.w / 2, sb.u + sb.w / 2 }) if (fabsf(u - endU) < w0 / 2 + 10.5f) return false;
            if (roadRot >= 0 && roadHalf > 0) {
                // the driveway needs a street in front of it: not cut away by a stop, not within 14 m of a street end /
                // junction (plan log: kiosk, pub, nodes beside a stop got no driveway)
                bool street = false;
                for (auto& rd : r.roads) {
                    if (rd.curve || fabsf(rd.v1 - ln.v) > 0.5f || fabsf(rd.v2 - ln.v) > 0.5f) continue;
                    float a2 = std::min(rd.u1, rd.u2), b2 = std::max(rd.u1, rd.u2);
                    if (u > a2 + 14 && u < b2 - 14) { street = true; break; }
                }
                if (!street) return false;
            }
            if (!commit) return true;
            Placed pb{ it.type, u, cv, w0, d0, it.rotated };
            pb.rot = side > 0 ? (it.rot + 2) & 3 : it.rot;
            if (roadRot >= 0) { pb.rot = roadRot; pb.rotated = (roadRot & 1) != 0; }
            SetOrigin(pb, in, r.buildings.size());
            pb.net = (signed char)net; pb.role = (signed char)role; pb.grp = (short)grp;
            r.buildings.push_back(pb);
            return true;
        };
        // the free lot nearest to a point, or the one with the best score
        auto placeBest = [&](const Item& it, const std::function<float(float, float)>& score, int net, int role, int grp) {
            float best = -1e18f; const Lane* bl = nullptr; int bs = 0; float bu = 0;
            for (auto& ln : lanes) for (int side = -1; side <= 1; side += 2)
                for (float u = ln.L + margin + it.w / 2; u < ln.R - margin - it.w / 2; u += 6) {
                    float cv = ln.v + side * (hw + front + (it.d - kApron) / 2);
                    float sc = score(u, cv);
                    if (sc <= best) continue;
                    if (tryAt(it, ln, side, u, net, role, grp, false)) { best = sc; bl = &ln; bs = side; bu = u; }
                }
            return bl && tryAt(it, *bl, bs, bu, net, role, grp, true);
        };
        // utility nodes at their spots
        int unplacedSvc = 0;
        std::vector<Item> failedSvc;        // services that found no lot in the rows: the infill tries them first
        if (sites) for (int k = 0; k < 4; ++k) {
            if (!in.utilBuild[k] || utilType[k][0] < 0) continue;
            for (size_t s = 0; s < sites[k].size(); ++s) {
                V2 st = sites[k][s]; short g = (short)utilGrp[k]++;
                auto nearSite = [&](float u, float v) { return -hypotf(u - st.u, v - st.v); };
                if (!placeBest((k == 3 ? PowerRoom(MakeItem(utilType[k][0])) : MakeItem(utilType[k][0])), nearSite, k, 0, g)) { ++r.unplaced; continue; }
                if (k == 3 && in.powerTrafo && utilType[3][1] >= 0 && g % trafoOuts == 0) {
                    // the transformer goes to the outskirts (user: the centre is for shops and services; the feed comes
                    // from outside anyway): the free lot farthest from the outline's middle
                    float mu = 0, mv = 0; for (auto& q : in.poly) { mu += q.u / in.poly.size(); mv += q.v / in.poly.size(); }
                    auto farOut = [&](float u, float v) { return hypotf(u - mu, v - mv); };
                    placeBest(MakeItem(utilType[3][1]), farOut, 3, 1, g);
                }
            }
        }
        // services: farthest from the same kind; the first of a kind as close to the stop / centre as possible
        V2 centre = r.stops.empty() ? V2{ crossU, roadV } : r.stops[0];
        if (in.boiler && in.utilBuild[2]) {
            int bt = -1; for (size_t t = 0; t < all.size(); ++t) if (all[t].id == "heating_plant_small") bt = (int)t;
            if (bt >= 0) {
                auto farScore = [&](float u, float v) { return hypotf(u - centre.u, v - centre.v); };
                if (!placeBest(MakeItem(bt), farScore, -1, 0, 0)) { ++unplacedSvc; failedSvc.push_back(MakeItem(bt)); }
            }
        }
        // shops / kindergartens / schools for the houses past the walking norm: the free lot nearest the point
        for (auto& f : in.forceSvc) {
            auto nearPt = [&](float u, float v) { return -hypotf(u - f.first.u, v - f.first.v); };
            if (!placeBest(MakeItem(f.second), nearPt, -1, 0, 0)) Log("plan: no lot for %s near %.0f %.0f", all[f.second].id.c_str(), f.first.u, f.first.v);
        }
        // Shops / kindergartens / schools (user, 2026-11-29: "fix the shops in the village"): "farthest from the same
        // kind" sent them to the corners, half their 400 m reach outside the district. Instead each goes where it
        // reaches the most house lots (points along the streets) that no building of its kind reaches yet; walking
        // along the streets is longer than the straight line, so the reach counts as 0.8 of the norm, Manhattan.
        std::vector<V2> lotPts;
        {
            float len = 0; for (auto& ln : lanes) len += std::max(0.0f, ln.R - ln.L);
            const float step = std::max(24.0f, len / 1500);
            for (auto& ln : lanes) for (float u = ln.L + step / 2; u < ln.R; u += step) lotPts.push_back({ u, ln.v });
        }
        for (auto& it : svcs) {
            const std::string& cat = all[it.type].category;
            if (float R = NormRadius(cat) * 0.8f; R > 0 && !lotPts.empty()) {
                std::vector<char> served(lotPts.size(), 0);
                for (auto& b : r.buildings) if (all[b.type].category == cat)
                    for (size_t p = 0; p < lotPts.size(); ++p) if (fabsf(lotPts[p].u - b.u) + fabsf(lotPts[p].v - b.v) < R) served[p] = 1;
                auto gain = [&](float u, float v) {
                    int n = 0;
                    for (size_t p = 0; p < lotPts.size(); ++p) if (!served[p] && fabsf(lotPts[p].u - u) + fabsf(lotPts[p].v - v) < R) ++n;
                    return (float)n - 0.001f * hypotf(u - centre.u, v - centre.v);
                };
                if (!placeBest(it, gain, -1, 0, 0)) { ++unplacedSvc; failedSvc.push_back(it); }
                continue;
            }
            auto score = [&](float u, float v) {
                float dmin = 1e9f;
                for (auto& b : r.buildings) if (all[b.type].category == cat) dmin = std::min(dmin, hypotf(u - b.u, v - b.v));
                float dc = hypotf(u - centre.u, v - centre.v);
                return dmin > 1e8f ? -dc : dmin - 0.05f * dc;
            };
            if (!placeBest(it, score, -1, 0, 0)) { ++unplacedSvc; failedSvc.push_back(it); }
        }
        size_t hi = 0; int cap = 0;
        // services that found no lot in the rows try the free gaps before the houses take them (a 37 x 55 m cinema
        // never fitted after the houses, in-game 2026-11-29)
        // Infill (user, 2026-11-29: "it says 10 buildings did not fit, but I can still put them there"): the houses
        // left over try every free spot inside the area, in all four turns - between the rows, behind the services,
        // at the ends - as long as the lot with its apron is clear of buildings, streets and the outline, the
        // ground is flat enough and the entrance has a street within 40 m (its footpath comes from the path search
        // like any other entrance).
        auto infill = [&](bool svcOnly) {
        if (hi < houses.size() || !failedSvc.empty()) {
            int added = 0, courtHouses = 0;
            auto roadClear = [&](float cu, float cv, float w, float d, float extra) {
                for (auto& rd : r.roads) {
                    float du = rd.u2 - rd.u1, dv = rd.v2 - rd.v1, l2 = du * du + dv * dv;
                    const float hu = w / 2 + rd.width / 2 + extra, hv = d / 2 + rd.width / 2 + extra;
                    for (int k = 0; k <= 8; ++k) {
                        float t = k / 8.0f, pu = rd.u1 + du * t, pv = rd.v1 + dv * t;
                        if (fabsf(pu - cu) < hu && fabsf(pv - cv) < hv) return false;
                        if (l2 < 1) break;
                    }
                    // a long piece: the nearest point too
                    if (l2 > 1) {
                        float t = std::clamp(((cu - rd.u1) * du + (cv - rd.v1) * dv) / l2, 0.0f, 1.0f);
                        float pu = rd.u1 + du * t, pv = rd.v1 + dv * t;
                        if (fabsf(pu - cu) < hu && fabsf(pv - cv) < hv) return false;
                    }
                }
                return true;
            };
            auto lotsClear = [&](float cu, float cv, float w, float d) {
                for (auto& o : r.buildings) {
                    float ow = o.w + (o.rotated ? kApron : kSide), od = o.d + (o.rotated ? kSide : kApron);   // the other one's apron too
                    if (fabsf(o.u - cu) < (w + ow) / 2 && fabsf(o.v - cv) < (d + od) / 2) return false;
                }
                return true;
            };
            auto nearStreet = [&](float pu, float pv) {
                float best = 1e9f;
                for (auto& rd : r.roads) {
                    float du = rd.u2 - rd.u1, dv = rd.v2 - rd.v1, l2 = du * du + dv * dv;
                    float t = l2 > 0 ? std::clamp(((pu - rd.u1) * du + (pv - rd.v1) * dv) / l2, 0.0f, 1.0f) : 0.0f;
                    best = std::min(best, hypotf(rd.u1 + du * t - pu, rd.v1 + dv * t - pv));
                }
                return best;
            };
            // Courtyard paths (user, 2026-11-29: "houses without a road connection can also stand as a little block"):
            // between two parallel streets whose rows left the middle of the block empty, a footpath runs along the
            // middle from cross street to cross street, its ends on their axes (joined there like an entrance link);
            // infill houses may then face that path instead of a street.
            std::vector<PathSeg> court;
            {
                std::vector<float> hv;
                for (auto& rd : r.roads) if (!rd.curve && fabsf(rd.v1 - rd.v2) < 0.01f) hv.push_back(rd.v1);
                std::sort(hv.begin(), hv.end());
                hv.erase(std::unique(hv.begin(), hv.end(), [](float a, float b) { return fabsf(a - b) < 1; }), hv.end());
                auto freeAt = [&](float u, float v) {
                    if (!PolyContains(in.poly, u, v)) return false;
                    for (auto& o : r.buildings) if (fabsf(o.u - u) < o.w / 2 + 6 && fabsf(o.v - v) < o.d / 2 + 6) return false;
                    for (auto& rd : r.roads) {
                        float du = rd.u2 - rd.u1, dv = rd.v2 - rd.v1, l2 = du * du + dv * dv;
                        float t = l2 > 0 ? std::clamp(((u - rd.u1) * du + (v - rd.v1) * dv) / l2, 0.0f, 1.0f) : 0.0f;
                        if (hypotf(rd.u1 + du * t - u, rd.v1 + dv * t - v) < rd.width / 2 + 1) return false;
                    }
                    return true;
                };
                auto verticalAxisAt = [&](float u, float v, float dir) -> float {   // nearest vertical street axis from u toward dir
                    float best = 1e9f, at = 0;
                    for (auto& rd : r.roads) if (!rd.curve && fabsf(rd.u1 - rd.u2) < 0.01f && v > std::min(rd.v1, rd.v2) + 14 && v < std::max(rd.v1, rd.v2) - 14) {
                        float d = (rd.u1 - u) * dir;
                        if (d > 0 && d < best) { best = d; at = rd.u1; }
                    }
                    return best < 20 ? at : 1e9f;
                };
                for (size_t k = 0; k + 1 < hv.size(); ++k) {
                    float va = hv[k], vb = hv[k + 1];
                    if (vb - va < 60) continue;
                    float vm = (va + vb) / 2;
                    float runStart = 1e9f;
                    for (float u = minU; u <= maxU + 1; u += 1) {
                        bool f = u <= maxU && freeAt(u, vm);
                        if (f && runStart > 1e8f) runStart = u;
                        if (!f && runStart < 1e8f) {
                            float ua = runStart, ub = u - 1; runStart = 1e9f;
                            if (ub - ua < 40) continue;
                            float axL = verticalAxisAt(ua, vm, -1), axR = verticalAxisAt(ub, vm, 1);
                            if (axL > 1e8f || axR > 1e8f) continue;          // both ends must reach a cross street
                            court.push_back({ axL, vm, axR, vm });
                            Log("plan: courtyard path at v %.0f from u %.0f to %.0f", vm, axL, axR);
                        }
                    }
                }
            }
            // services that did not fit (a cinema in the 2026-11-29 test) first, then the houses
            std::vector<Item> queue = failedSvc; failedSvc.clear();
            const size_t nSvcQ = queue.size();
            if (!svcOnly) for (size_t j = hi; j < houses.size(); ++j) queue.push_back(houses[j]);
            int svcAdded = 0;
            std::vector<int> noRoomType;     // a house type that found no gap: the same type will not either (each try
                                             // scans every 3 m spot - 157 cottages left over took minutes)
            for (size_t qi = 0; qi < queue.size(); ++qi) {
                const bool isSvc = qi < nSvcQ;
                if (!isSvc && !(in.fillAll || cap < in.population)) break;
                const Item& it = queue[qi];
                if (!isSvc && std::find(noRoomType.begin(), noRoomType.end(), it.type * 4 + (it.rot & 3)) != noRoomType.end()) continue;
                const BuildingType& bt = all[it.type];
                bool placed = false;
                // the spots in turn: bottom-up for houses; a shop / kindergarten / school (user, 2026-11-29: village of
                // cottages - they did not fit the shallow rows and the first free gap was the district's edge, 2379 of
                // 2667 houses past the shop norm) tries first where it reaches the most street lots its kind does not
                std::vector<V2> spots;
                for (float v = minV + 4; v < maxV - 4; v += 3) for (float u = minU + 4; u < maxU - 4; u += 3) spots.push_back({ u, v });
                if (float Rn = NormRadius(bt.category) * 0.8f; isSvc && Rn > 0 && !lotPts.empty()) {
                    std::vector<char> served(lotPts.size(), 0);
                    for (auto& o : r.buildings) if (all[o.type].category == bt.category)
                        for (size_t q = 0; q < lotPts.size(); ++q) if (fabsf(lotPts[q].u - o.u) + fabsf(lotPts[q].v - o.v) < Rn) served[q] = 1;
                    std::vector<std::pair<float, V2>> sc;      // coarse 24 m cells by reach, each tried with its 3 m spots
                    for (float v = minV + 4; v < maxV - 4; v += 24) for (float u = minU + 4; u < maxU - 4; u += 24) {
                        int n = 0;
                        for (size_t q = 0; q < lotPts.size(); ++q) if (!served[q] && fabsf(lotPts[q].u - u) + fabsf(lotPts[q].v - v) < Rn) ++n;
                        sc.push_back({ (float)n, { u, v } });
                    }
                    std::stable_sort(sc.begin(), sc.end(), [](const std::pair<float, V2>& x, const std::pair<float, V2>& y) { return x.first > y.first; });
                    spots.clear();
                    for (auto& c : sc) for (float dv = 0; dv < 24; dv += 3) for (float du = 0; du < 24; du += 3) spots.push_back({ c.second.u + du, c.second.v + dv });
                }
                for (size_t si = 0; si < spots.size() && !placed; ++si)
                for (int t = 0; t < 4 && !placed; ++t) {
                    const float u = spots[si].u, v = spots[si].v;
                    int rot = (it.rot + t) & 3; bool usedCourt = false;
                    bool sw = (t & 1) != 0;
                    float lw = sw ? it.d : it.w, ld = sw ? it.w : it.d;        // lot with apron, in plan axes
                    if (!PolyContains(in.poly, u - lw / 2, v - ld / 2) || !PolyContains(in.poly, u + lw / 2, v - ld / 2) ||
                        !PolyContains(in.poly, u - lw / 2, v + ld / 2) || !PolyContains(in.poly, u + lw / 2, v + ld / 2)) continue;
                    if (!lotsClear(u, v, lw, ld) || !roadClear(u, v, lw, ld, 1.0f)) continue;
                    if (busy(u, v, lw, ld) || heightRange(u, v, lw, ld) > in.maxDiff) continue;
                    Placed pb{ it.type, u, v, sw ? it.d - kApron : it.w - kSide, sw ? it.w - kSide : it.d - kApron, ((it.rot + t) & 1) != 0 };
                    pb.rot = rot;
                    SetOrigin(pb, in, r.buildings.size());
                    const Conn* ce = nullptr;     // a service with vehicles looks at the street with its road exit
                    if (bt.needsRoad) for (auto& c : bt.conns) if (c.kind == 1) { ce = &c; break; }
                    if (!ce) for (auto& c : bt.conns) if (c.kind == 0) { ce = &c; break; }
                    if (ce) {
                        V2 e = PlacedTurn(pb, ce->x, ce->z); e.u += pb.ou; e.v += pb.ov;
                        if (nearStreet(e.u, e.v) > 40) continue;
                        // the entrance must look at a street straight ahead (<= 35 m, no lot in between): an infill house
                        // facing a back yard stayed unjoined in the game (3 of 4, 2026-11-29)
                        V2 n = PlacedTurn(pb, ce->dx, ce->dz); float nl = hypotf(n.u, n.v);
                        if (nl < 0.01f) continue;
                        n.u /= nl; n.v /= nl;
                        bool hit = false, blocked = false;
                        const float reach = 20.0f;   // long links across yards looked wild (35 m before)
                        for (float d = 2; d <= reach && !hit && !blocked; d += 1) {
                            float pu = e.u + n.u * d, pv = e.v + n.v * d;
                            for (auto& rd : r.roads) {
                                float du = rd.u2 - rd.u1, dv = rd.v2 - rd.v1, l2 = du * du + dv * dv;
                                float tt = l2 > 0 ? std::clamp(((pu - rd.u1) * du + (pv - rd.v1) * dv) / l2, 0.0f, 1.0f) : 0.0f;
                                if (hypotf(rd.u1 + du * tt - pu, rd.v1 + dv * tt - pv) < rd.width / 2) { hit = true; break; }
                            }
                            for (auto& o : r.buildings) if (fabsf(o.u - pu) < o.w / 2 && fabsf(o.v - pv) < o.d / 2) { blocked = true; break; }
                        }
                        if (!hit || blocked) {
                            // or a courtyard path straight ahead within 12 m
                            bool onCourt = false;
                            for (auto& cp : court) {
                                float du = cp.u2 - cp.u1, dv = cp.v2 - cp.v1, l2 = du * du + dv * dv;
                                for (float d = 2; d <= 12 && !onCourt; d += 1) {
                                    float pu = e.u + n.u * d, pv = e.v + n.v * d;
                                    float tt = l2 > 0 ? std::clamp(((pu - cp.u1) * du + (pv - cp.v1) * dv) / l2, 0.0f, 1.0f) : 0.0f;
                                    if (hypotf(cp.u1 + du * tt - pu, cp.v1 + dv * tt - pv) < 1.0f) onCourt = true;
                                }
                            }
                            if (!onCourt) continue;
                            usedCourt = true;
                        }
                    }
                    r.buildings.push_back(pb); if (!isSvc) { cap += bt.capacity; ++added; } placed = true; if (usedCourt) ++courtHouses;
                }
                if (placed && isSvc) { ++svcAdded; --unplacedSvc; }
                if (!placed && !isSvc) noRoomType.push_back(it.type * 4 + (it.rot & 3));
                else if (!placed && isSvc) failedSvc.push_back(it);   // tried again after the houses
                else if (placed) {                 // the house queue keeps its order: move this one to houses[hi]
                    for (size_t j = hi; j < houses.size(); ++j) if (houses[j].type == it.type) { std::swap(houses[hi], houses[j]); break; }
                    ++hi;
                }
            }
            if (svcAdded) Log("plan: infill - %d services that did not fit in the rows placed in gaps", svcAdded);
            // courtyard paths are kept only when houses face them
            if (courtHouses) for (auto& cp : court) r.paths.push_back(cp);
            if (added) Log("plan: infill - %d more houses in the gaps (any turn), %d of them facing a courtyard path", added, courtHouses);
        }
        };
        infill(true);
        // houses: lane by lane, both sides, from the main street outwards
        for (auto& ln : lanes) for (int side = -1; side <= 1 && hi < houses.size(); side += 2) {
            float u = ln.L + margin;
            int fails = 0;
            while (hi < houses.size() && u < ln.R - margin && (in.fillAll || cap < in.population)) {
                const Item& it = houses[hi];
                float cu = u + (it.w - kSide) / 2;
                bool ok = tryAt(it, ln, side, cu, -1, 0, 0, true);
                if (!ok) {   // a gap too small for this one: the next smaller type in the queue may still fit
                    for (size_t j = hi + 1; j < houses.size() && !ok; ++j) {
                        if (houses[j].type == it.type || houses[j].w >= it.w) continue;
                        float cj = u + (houses[j].w - kSide) / 2;
                        if (tryAt(houses[j], ln, side, cj, -1, 0, 0, true)) { std::swap(houses[hi], houses[j]); cu = cj; ok = true; }
                    }
                }
                if (ok) { const Item& pl = houses[hi]; cap += all[pl.type].capacity; ++hi; u = cu + (pl.w - kSide) / 2 + std::max(gap, 2.0f); fails = 0; }
                else { u += 3; if (++fails > 400) break; }
            }
        }
        infill(false);
        r.unplaced += (int)(houses.size() - hi) + unplacedSvc;
    } else if (!in.blocks) {
    size_t i = 0;
    // one row of buildings between vlo and vhi, facing the path at pathV
    auto placeRow = [&](float vlo, float vhi, bool north, float pathV, size_t limit, float& rowL, float& rowR) {
        float L = -1e9f, R = 1e9f, l, rr;
        const float scan[3] = { vlo + 0.5f, (vlo + vhi) / 2, vhi - 0.5f };
        for (float sv : scan) { if (!PolyScan(in.poly, sv, l, rr)) return 0; L = std::max(L, l); R = std::min(R, rr); }
        int placed = 0;
        float u = L + margin;
        while (i < limit || !pending.empty()) {       // nodes asked for by the last building still get their spot
            if (sites && i < limit && pending.empty() && queued.empty()) {
                // this building stands at a spot chosen for a utility node (or just past it in the row): the node follows
                // right after it, the switch / transformer after the nodes
                const Item& h = items[i];
                float hu = u + h.w / 2, hv = north ? vlo + h.d / 2 : vhi - h.d / 2;
                std::vector<Pend> helpers;
                for (int k = 0; k < 4; ++k) {
                    if (!in.utilBuild[k] || utilType[k][0] < 0) continue;
                    for (size_t s = 0; s < sites[k].size(); ++s) {
                        const V2& st = sites[k][s];
                        if (siteDone[k][s] || !(hypotf(st.u - hu, st.v - hv) < 25 || (fabsf(st.v - hv) < 6 && hu > st.u))) continue;
                        siteDone[k][s] = 1;
                        short g = (short)utilGrp[k]++;
                        queued.push_back({ (k == 3 ? PowerRoom(MakeItem(utilType[k][0])) : MakeItem(utilType[k][0])), (signed char)k, 0, g });
                        if (utilType[k][1] >= 0 && (k < 3 ? in.utilChain : (in.powerTrafo && g % trafoOuts == 0))) helpers.push_back({ MakeItem(utilType[k][1]), (signed char)k, 1, g });
                    }
                }
                for (auto& hp : helpers) queued.push_back(hp);
            }
            const bool util = !pending.empty();
            Item it = util ? pending.front().it : items[i];
            bool side = false;      // turned a quarter: entrance along the row, the footpath link is routed round it
            if (it.d > vhi - vlo + 0.01f || u + it.w > R - margin) {
                // dense packing: the end of a row (or a shallow strip) still takes the building turned a quarter
                Item t = it;
                t.w = it.d - kApron + kSide; t.d = it.w - kSide + kApron;
                t.rot = (it.rot + 1) & 3; t.rotated = !it.rotated;
                if (t.d <= vhi - vlo + 0.01f && u + t.w <= R - margin) { it = t; side = true; }
            }
            // A utility node with vehicles (substation booth, transformer yard, heat point...) is turned so that its road
            // connection looks at the nearest street and stands on the street side of the row: its driveway is a
            // short straight stub. Its connections may be on a short side, so any of the four turns is allowed.
            bool roadTurn = false; int roadRot = 0; float rfw = 0, rfd = 0, roadWant = 1;
            if (util && all[it.type].needsRoad && roadHalf > 0) {
                const BuildingType& t = all[it.type];
                // the street is looked for from the row's own edges and only where it runs past the node (u overlap):
                // nearest to the row's middle picked the far street in a block of two back-to-back rows and the heat
                // point faced the houses behind it, with no driveway (user screenshot + village log 2026-11-29)
                float pu = u + it.w / 2, dBelow = 1e9f, dAbove = 1e9f;
                for (auto& rd : r.roads) {
                    if (fabsf(rd.v1 - rd.v2) >= 0.01f || pu < std::min(rd.u1, rd.u2) || pu > std::max(rd.u1, rd.u2)) continue;
                    if (rd.v1 <= vlo + 0.1f) dBelow = std::min(dBelow, vlo - rd.v1);
                    if (rd.v1 >= vhi - 0.1f) dAbove = std::min(dAbove, rd.v1 - vhi);
                }
                if (dBelow > 1e8f && dAbove > 1e8f) roadWant = north ? -1.0f : 1.0f;
                else roadWant = fabsf(dBelow - dAbove) < 1.0f ? (north ? -1.0f : 1.0f) : dBelow < dAbove ? -1.0f : 1.0f;
                for (auto& c : t.conns) if (c.kind == 1) {
                    float l = hypotf(c.dx, c.dz);
                    for (int rr = 0; rr < 4 && l > 0.01f; ++rr) if (Turn(rr, c.dx, c.dz).v * roadWant > 0.7f * l) { roadRot = rr; roadTurn = true; break; }
                    break;
                }
                if (roadTurn) {
                    rfw = (roadRot & 1) ? t.sz : t.sx; rfd = (roadRot & 1) ? t.sx : t.sz;
                    it.w = rfw + kSide; it.d = rfd + 2.0f; it.rot = roadRot; it.rotated = (roadRot & 1) != 0;
                }
            }
            if (it.d > vhi - vlo + 0.01f) { if (util) { pending.pop_front(); continue; } break; }
            if (u + it.w > R - margin) break;
            if (u < spineU + corridor && u + it.w > spineU - corridor) { u = spineU + corridor; continue; }  // leave the spine free
            float cu = u + it.w / 2;
            float cv = north ? vlo + it.d / 2 : vhi - it.d / 2;
            if (roadTurn) cv = roadWant < 0 ? vlo + it.d / 2 : vhi - it.d / 2;        // pressed to the street side
            if (util && all[it.type].needsRoad) {
                // a node with vehicles only in a row facing a street: anywhere else its driveway loops round the rows
                float gapToStreet = 1e9f;
                for (auto& rd : r.roads) if (fabsf(rd.v1 - rd.v2) < 0.01f && cu > std::min(rd.u1, rd.u2) && cu < std::max(rd.u1, rd.u2))
                    gapToStreet = std::min(gapToStreet, fabsf(cv - rd.v1) - it.d / 2 - rd.width / 2);
                if (!r.roads.empty() && gapToStreet > 16.0f) { pending.pop_front(); ++r.unplaced; continue; }
            }
            if (busy(cu, cv, it.w, it.d)) { u += 6; ++r.busySkipped; continue; }                        // something is already built here
            if (heightRange(cu, cv, it.w, it.d) > in.maxDiff) { u += 6; ++r.steepSkipped; continue; }   // too steep here
            Placed pb{ it.type, cu, cv, it.w - (side ? kApron : kSide), it.d - (side ? kSide : kApron), it.rotated };
            pb.rot = side ? it.rot : (it.rot + (north ? 2 : 0)) & 3;   // the entrance looks at this row's footpath
            if (roadTurn) { pb.rot = roadRot; pb.w = rfw; pb.d = rfd; pb.rotated = (roadRot & 1) != 0; }
            else if (all[it.type].needsRoad && roadHalf > 0) {
                // a building that needs vehicles turns its road connection toward the street (a half turn keeps the
                // footprint), so its driveway is short and direct instead of running round the rows
                for (auto& c : all[it.type].conns) if (c.kind == 1) {
                    float nearV = roadV, bd = 1e9f;
                    for (auto& rd : r.roads) if (rd.v1 == rd.v2 && fabsf(rd.v1 - cv) < bd) { bd = fabsf(rd.v1 - cv); nearV = rd.v1; }
                    float want = nearV < cv ? -1.0f : 1.0f;
                    if (Turn(pb.rot, c.dx, c.dz).v * want < 0) pb.rot = (pb.rot + 2) & 3;
                    break;
                }
            }
            SetOrigin(pb, in, r.buildings.size());
            if (util) { pb.net = pending.front().net; pb.role = pending.front().role; pb.grp = pending.front().grp; }
            r.buildings.push_back(pb);
            rowL = std::min(rowL, cu - it.w / 2 + 4); rowR = std::max(rowR, cu + it.w / 2 - 4);
            u += it.w + gap; ++placed;
            if (util) pending.pop_front(); else { ++i; pending.insert(pending.end(), queued.begin(), queued.end()); queued.clear(); }
        }
        return placed;
    };

    struct StripInfo { float pathV, l, r; };
    std::vector<StripInfo> stripsUp, stripsDown;    // in order, going away from the street
    bool curUp = true;
    // one strip: south row, footpath, north row (rows = 1: only the row next to the previous strip)
    auto strip = [&](float lo, float hi, float depth, int rows = 2) {
        size_t limit = std::min(items.size(), i + 40);
        bool southOnly = rows == 1 && curUp, northOnly = rows == 1 && !curUp;
        float pathV = northOnly ? lo + band / 2 : lo + depth + band / 2;
        float rowL = 1e9f, rowR = -1e9f;
        int placed = 0;
        if (!northOnly) placed += placeRow(lo, lo + depth, false, pathV, limit, rowL, rowR);
        if (!southOnly) placed += placeRow(pathV + band / 2, hi, true, pathV, limit, rowL, rowR);
        if (placed) {
            r.paths.push_back({ rowL - 4, pathV, rowR + 4, pathV });
            (curUp ? stripsUp : stripsDown).push_back({ pathV, rowL - 4, rowR + 4 });
        }
        return placed;
    };
    auto nextDepth = [&]() {
        float d = 0;
        for (size_t k = i; k < items.size() && k < i + 16; ++k) d = std::max(d, items[k].d);
        for (auto& p : pending) d = std::max(d, p.it.d);
        return d;
    };

    // fill strips alternately above and below the street so that everything stays close to it
    float up = roadV + roadBand, down = roadV - roadBand;
    bool upDone = false, downDone = false;
    float nextUpStreet = in.streetSpacing, nextDownStreet = in.streetSpacing;
    int emptyUp = 0, emptyDown = 0;
    while ((i < items.size() || !pending.empty()) && !(upDone && downDone)) {
        for (int side = 0; side < 2 && (i < items.size() || !pending.empty()); ++side) {
            bool goUp = side == 0;
            if (goUp ? upDone : downDone) continue;
            // a parallel street every "streetSpacing" metres, so that the whole area gets road access
            float& nextStreet = goUp ? nextUpStreet : nextDownStreet;
            if (roadHalf > 0 && in.streetSpacing > 0 && (goUp ? up - roadV : roadV - down) >= nextStreet) {
                float sv = goUp ? up + roadBand : down - roadBand, L, R;
                bool fits = goUp ? sv + roadBand < maxV - margin : sv - roadBand > minV + margin;
                if (fits && PolyScan(in.poly, sv, L, R) && R - L > 30) {
                    r.roads.push_back({ L, sv, R, sv, roadHalf * 2 });
                    float nearV = goUp ? sv - roadHalf - 2 : sv + roadHalf + 2, farV = goUp ? sv + roadHalf + 2 : sv - roadHalf - 2;
                    r.paths.push_back({ L, nearV, R, nearV });
                    r.paths.push_back({ L, farV, R, farV });
                    auto& list = goUp ? stripsUp : stripsDown;
                    list.push_back({ nearV, L, R });
                    list.push_back({ farV, L, R });
                    if (goUp) up = sv + roadBand; else down = sv - roadBand;
                }
                nextStreet += in.streetSpacing;
            }
            float depth = nextDepth(), h = 2 * depth + band;
            float lo = goUp ? up : down - h, hi = lo + h;
            curUp = goUp;
            if (goUp ? hi > maxV - margin : lo < minV + margin) {
                // no room for a full strip: one last single row with its footpath, if that fits
                float h1 = depth + band;
                float lo1 = goUp ? up : down - h1, hi1 = lo1 + h1;
                if (!(goUp ? hi1 > maxV - margin : lo1 < minV + margin)) strip(lo1, hi1, depth, 1);
                (goUp ? upDone : downDone) = true; continue;
            }
            int placed = strip(lo, hi, depth);
            int& empty = goUp ? emptyUp : emptyDown;
            empty = placed ? 0 : empty + 1;
            float stepBy = placed ? h + gap : 12.0f;          // nothing fitted: slide a little and try again
            if (goUp) up += stepBy; else down -= stepBy;
            if (empty > 40) (goUp ? upDone : downDone) = true;
        }
    }
    r.unplaced = (int)(items.size() - i);

    // Links between neighbouring strips (and the street): a short footpath across, placed as close to the stop
    // as possible where it stays inside both footpaths' extents and does not run through a building.
    auto blocked = [&](float u, float v1, float v2) {
        if (v1 > v2) std::swap(v1, v2);
        for (auto& b : r.buildings)
            if (!b.stop && fabsf(b.u - u) < b.w / 2 + 3.5f && b.v + b.d / 2 > v1 && b.v - b.d / 2 < v2) return true;   // the game refuses a path along a building wall (its apron)
        return false;
    };
    auto link = [&](const StripInfo& a, const StripInfo& b) {
        float lo = std::max(a.l, b.l), hi = std::min(a.r, b.r);
        if (hi < lo) return false;
        for (int k = 0; k < 400; ++k) {
            float cu = spineU + (k % 2 ? 1 : -1) * (float)((k + 1) / 2) * 2.0f;
            if (cu < lo || cu > hi) { if (spineU + k < lo && spineU - k > hi) break; continue; }
            if (blocked(cu, a.pathV, b.pathV)) continue;
            // a stop stands on the street: the footpath stops at its edge (the game refuses a path into the model),
            // the stop's own entrances take people on
            float va = a.pathV;
            for (auto& st : r.buildings) if (st.stop && fabsf(cu - st.u) < st.w / 2 + 1.0f) {
                float sgn = b.pathV > a.pathV ? 1.0f : -1.0f, edge = st.v + sgn * (st.d / 2 + 1.0f);
                if ((edge - a.pathV) * sgn > 0 && (b.pathV - edge) * sgn > 5.5f) va = edge;
            }
            r.paths.push_back({ cu, va, cu, b.pathV });
            return true;
        }
        Log("plan: no link between footpaths v %.1f [%.1f..%.1f] and v %.1f [%.1f..%.1f], spine %.1f", a.pathV, a.l, a.r, b.pathV, b.l, b.r, spineU);
        return false;
    };
    for (int side = 0; side < 2; ++side) {
        auto& list = side == 0 ? stripsUp : stripsDown;
        StripInfo prev{}; bool havePrev = false;
        if (roadHalf > 0 && !r.roads.empty()) {
            float pv = side == 0 ? roadV + roadHalf + 2 : roadV - roadHalf - 2;     // the pavement on this side
            float ru1 = 1e9f, ru2 = -1e9f;            // the whole street, not only its first piece (stops cut it)
            for (auto& rd : r.roads) if (fabsf(rd.v1 - roadV) < 0.01f && fabsf(rd.v2 - roadV) < 0.01f) { ru1 = std::min(ru1, std::min(rd.u1, rd.u2)); ru2 = std::max(ru2, std::max(rd.u1, rd.u2)); }
            if (ru1 > ru2) { ru1 = r.roads[0].u1; ru2 = r.roads[0].u2; }
            prev = { pv, ru1, ru2 }; havePrev = true;
        } else if (side == 1 && !stripsUp.empty()) { prev = stripsUp[0]; havePrev = true; }
        for (auto& st : list) {
            if (havePrev && !(in.crossRoad && roadHalf > 0)) link(prev, st);
            prev = st; havePrev = true;
        }
    }
    if (in.crossRoad && roadHalf > 0) {
        std::vector<V2> tp; for (auto& q : in.poly) tp.push_back({ q.v, q.u });       // scan across: swap the axes
        float B, T;
        if (PolyScan(tp, spineU, B, T) && T - B > 30) {
            std::vector<float> cuts{ B };
            for (auto& rd : r.roads) if (rd.v1 == rd.v2 && rd.v1 > B + 5 && rd.v1 < T - 5 && spineU > std::min(rd.u1, rd.u2) && spineU < std::max(rd.u1, rd.u2)) cuts.push_back(rd.v1);
            cuts.push_back(T); std::sort(cuts.begin(), cuts.end());
            for (size_t k = 0; k + 1 < cuts.size(); ++k) r.roads.push_back({ spineU, cuts[k], spineU, cuts[k + 1], roadHalf * 2 });
            r.paths.push_back({ spineU - roadHalf - 2, B, spineU - roadHalf - 2, T });
            r.paths.push_back({ spineU + roadHalf + 2, B, spineU + roadHalf + 2, T });
        }
    } else if (roadHalf > 0 && !r.roads.empty() && (!stripsUp.empty() || !stripsDown.empty()))
        r.crossings.push_back({ spineU, roadV });
    } else {
        // ===== Microdistricts =====
        // A grid of streets cuts the area into blocks. Each block: houses along its edges with their backs to the
        // streets and the entrances to the courtyard, a ring footpath in the courtyard, gates through the edge rows
        // from the ring to every street, and the inside of the courtyard filled with strips (services first: school,
        // kindergarten...), each strip's footpath joining the ring. Services are dealt out over the blocks so that
        // the same kind never stands twice side by side.
        // perimeter blocks are small (the reference plans: ~150-200 m) - a 350 m block held few houses round a huge yard
        const float S = in.perimeter ? std::min(in.streetSpacing >= 80 ? in.streetSpacing : 180.0f, 180.0f) : in.streetSpacing >= 80 ? in.streetSpacing : 1e6f;
        const float hw = roadHalf;
        const float inset = 3.0f;                       // from the street's edge to the backs of the houses
        std::vector<float> hvs, vus;                    // horizontal streets (v), vertical streets (u)
        struct StopGap { float v, r0, r1, w0, w1; };
        std::vector<StopGap> extraStopGaps;
        // Street round the outline (user, 2026-11-29: "no road round the perimeter" - the switch worked for the village
        // only). Streets inside end on its axis; houses keep to the outline moved in by the ring and its verge (bpoly).
        std::vector<V2> lanePoly = in.poly, bpoly = in.poly; std::vector<RoadSeg> ringLegs;
        const bool ring = in.ringRoad && hw > 0 && in.poly.size() >= 3;
        if (ring) { lanePoly = RingRoad(in, hw, roadV, r, ringLegs); bpoly = InsetPoly(lanePoly, hw + inset); }
        if (hw > 0) {
            hvs.push_back(roadV);
            for (float v = roadV + S; v < maxV - 0.6f * S; v += S) hvs.push_back(v);
            for (float v = roadV - S; v > minV + 0.6f * S; v -= S) hvs.push_back(v);
            std::sort(hvs.begin(), hvs.end());
            // stops on the parallel streets too (user, 2026-11-29: "norms and stops" - on a big district the houses two
            // streets off the main one were 800 m from a stop): in the main street's stop columns, each street cut
            // where its stop stands, like the main street
            if (in.stopsAllStreets && in.stopType >= 0) {
                const BuildingType& st = all[in.stopType];
                float hl = 0; for (auto& c : st.conns) if (c.kind == 1) hl = std::max(hl, fabsf(c.x));
                if (hl < 5) hl = st.sx / 2;
                std::vector<float> cols; for (auto& sp : r.stops) cols.push_back(sp.u);
                std::sort(cols.begin(), cols.end());
                // every other street staggered by half a column step, so the stops fill the gaps between the columns
                std::vector<float> half;
                for (size_t c = 0; c + 1 < cols.size(); ++c) half.push_back((cols[c] + cols[c + 1]) / 2);
                if (cols.size() >= 2) { half.push_back(cols.front() - (cols[1] - cols[0]) / 2); half.push_back(cols.back() + (cols[1] - cols[0]) / 2); }
                for (float v : hvs) {
                    if (fabsf(v - roadV) < 1) continue;
                    const bool odd = (int)lroundf(fabsf(v - roadV) / S) % 2 == 1;
                    // the streets off the main one take both the columns and the half steps between them (a stop every
                    // ~190 m): the rows beyond them were still 400+ m on foot from a stop (in-game 146 of 667 houses)
                    std::vector<float> both = cols; if (S >= 220) both.insert(both.end(), half.begin(), half.end());   // small blocks (perimeter, 180 m): the stops would take their edge rows
                    (void)odd;
                    for (auto& sp : PolyScanAll(lanePoly, v)) for (float u : both) {
                        if (u < sp.first + hl + 25 || u > sp.second - hl - 25) continue;
                        Placed pb{ in.stopType, u + st.cx, v + st.cz, st.sx, st.sz, false };
                        pb.rot = 0; pb.ou = u; pb.ov = v; pb.stop = true;
                        r.buildings.push_back(pb);
                        r.stops.push_back({ u, v });
                        extraStopGaps.push_back({ v, u - hl, u + hl, u + st.cx - st.sx / 2 - 1, u + st.cx + st.sx / 2 + 1 });
                    }
                }
                Log("plan: %d stops on the parallel streets", (int)extraStopGaps.size());
            }
            for (float u = crossU; u < maxU - 0.6f * S; u += S) vus.push_back(u);
            for (float u = crossU - S; u > minU + 0.6f * S; u -= S) vus.push_back(u);
            if (!in.crossRoad && S > 1e5f) vus.clear();
            std::sort(vus.begin(), vus.end());
            for (auto& x : vus) for (auto& st : r.stops) if (fabsf(x - st.u) < 35) x = st.u + (x >= st.u ? 35.0f : -35.0f);
            // every span of a concave outline gets its street (the main street's other spans too)
            for (float v : hvs) for (auto& sp : PolyScanAll(lanePoly, v)) {
                float L = sp.first, R = sp.second;
                if (R - L < 30) continue;
                if (v == roadV) {
                    bool have = false;
                    for (auto& rd : r.roads) if (!rd.curve && fabsf(rd.v1 - roadV) < 0.01f && fabsf(rd.v2 - roadV) < 0.01f &&
                                                 std::max(rd.u1, rd.u2) > L + 1 && std::min(rd.u1, rd.u2) < R - 1) have = true;
                    if (have) continue;
                }
                // cut where a stop stands on this street (road through the stop, pavements round its shelters)
                std::vector<std::pair<float, float>> rg{ { L, R } }, wg{ { L, R } };
                auto cutOut = [](std::vector<std::pair<float, float>>& segs, float a, float b) {
                    std::vector<std::pair<float, float>> o;
                    for (auto& g : segs) {
                        if (b <= g.first || a >= g.second) { o.push_back(g); continue; }
                        if (a - g.first > 1) o.push_back({ g.first, a });
                        if (g.second - b > 1) o.push_back({ b, g.second });
                    }
                    segs.swap(o);
                };
                for (auto& gp : extraStopGaps) if (fabsf(gp.v - v) < 0.5f && gp.r0 > L && gp.r1 < R) { cutOut(rg, gp.r0, gp.r1); cutOut(wg, gp.w0, gp.w1); }
                for (auto& g : rg) r.roads.push_back({ g.first, v, g.second, v, hw * 2 });
                for (auto& g : wg) { r.paths.push_back({ g.first, v - hw - 2, g.second, v - hw - 2 }); r.paths.push_back({ g.first, v + hw + 2, g.second, v + hw + 2 }); }   // pavements: walking lines only
            }
            std::vector<V2> tp; for (auto& q : lanePoly) tp.push_back({ q.v, q.u });
            for (float u : vus) for (auto& sp : PolyScanAll(tp, u)) {
                float B = sp.first, T = sp.second;
                if (T - B < 30) continue;
                std::vector<float> cuts{ B };
                for (auto& rd : r.roads) if (!rd.curve && fabsf(rd.v1 - rd.v2) < 0.01f && rd.v1 > B + 5 && rd.v1 < T - 5 && u > std::min(rd.u1, rd.u2) && u < std::max(rd.u1, rd.u2)) cuts.push_back(rd.v1);
                cuts.push_back(T); std::sort(cuts.begin(), cuts.end());
                for (size_t k = 0; k + 1 < cuts.size(); ++k) if (cuts[k + 1] - cuts[k] > 10) r.roads.push_back({ u, cuts[k], u, cuts[k + 1], hw * 2 });
                r.paths.push_back({ u - hw - 2, B, u - hw - 2, T }); r.paths.push_back({ u + hw + 2, B, u + hw + 2, T });
            }
            if (ring) RingJunctions(r, ringLegs, hw);
        }
        // the blocks, nearest to the middle of the main street first
        struct Blk { float u0, u1, v0, v1; bool sS, sN, sW, sE; float sv, nv, wu, eu;
                     bool oS, oN, oW, oE;        // outer side facing the ring road
                     bool fS, fN, fW, fE;        // side pulled in from its street (fitted into the outline)
                     int q[3] = { 0, 0, 0 }; };  // shops / kindergartens / schools dealt to this block in advance
        std::vector<Blk> blks;
        {
            std::vector<float> ub{ minU }, vb{ minV };
            for (float u : vus) ub.push_back(u);
            ub.push_back(maxU);
            for (float v : hvs) vb.push_back(v);
            vb.push_back(maxV);
            auto edge = [&](float s, bool isStreetMain) { return isStreetMain ? roadBand + 1.0f : hw + inset; };
            // A block cut by the outline is pulled in until its edges lie inside (a crooked outline left whole blocks
            // empty: their edge rows fell outside, user screenshot 2026-11-29); a side moved far from its street keeps
            // its gate but no longer counts as lying on the street.
            auto fitBlock = [&](Blk& b) {
                const float u0 = b.u0, u1 = b.u1, v0 = b.v0, v1 = b.v1;
                for (int guard = 0; guard < 400; ++guard) {
                    if (b.u1 - b.u0 < 40 || b.v1 - b.v0 < 40) return false;
                    int out[4] = {}; const int N = 16;
                    for (int k = 0; k <= N; ++k) {
                        float t = (float)k / N, u = b.u0 + (b.u1 - b.u0) * t, v = b.v0 + (b.v1 - b.v0) * t;
                        if (!PolyContains(bpoly, u, b.v0)) ++out[0];
                        if (!PolyContains(bpoly, u, b.v1)) ++out[1];
                        if (!PolyContains(bpoly, b.u0, v)) ++out[2];
                        if (!PolyContains(bpoly, b.u1, v)) ++out[3];
                    }
                    int w = 0; for (int k = 1; k < 4; ++k) if (out[k] > out[w]) w = k;
                    if (out[w] == 0) break;
                    if (w == 0) b.v0 += 3; else if (w == 1) b.v1 -= 3; else if (w == 2) b.u0 += 3; else b.u1 -= 3;
                }
                if (b.u1 - b.u0 < 40 || b.v1 - b.v0 < 40) return false;
                b.fS = b.v0 - v0 > 12; b.fN = v1 - b.v1 > 12; b.fW = b.u0 - u0 > 12; b.fE = u1 - b.u1 > 12;
                return true;
            };
            for (size_t a = 0; a + 1 < ub.size(); ++a)
                for (size_t c = 0; c + 1 < vb.size(); ++c) {
                    Blk b{};
                    b.sW = a > 0; b.sE = a + 2 < ub.size(); b.sS = c > 0; b.sN = c + 2 < vb.size();
                    b.wu = ub[a]; b.eu = ub[a + 1]; b.sv = vb[c]; b.nv = vb[c + 1];
                    b.u0 = ub[a] + (b.sW ? edge(ub[a], false) : margin);
                    b.u1 = ub[a + 1] - (b.sE ? edge(ub[a + 1], false) : margin);
                    b.v0 = vb[c] + (b.sS ? edge(vb[c], vb[c] == roadV) : margin);
                    b.v1 = vb[c + 1] - (b.sN ? edge(vb[c + 1], vb[c + 1] == roadV) : margin);
                    // with the ring, the outer sides look at it: their gates run to its axis
                    if (ring) { b.oW = !b.sW; b.oE = !b.sE; b.oS = !b.sS; b.oN = !b.sN; }
                    if (!fitBlock(b)) continue;
                    blks.push_back(b);
                }
            std::sort(blks.begin(), blks.end(), [&](const Blk& x, const Blk& y) {
                return hypotf((x.u0 + x.u1) / 2 - crossU, (x.v0 + x.v1) / 2 - roadV) < hypotf((y.u0 + y.u1) / 2 - crossU, (y.v0 + y.v1) / 2 - roadV); });
        }
        // services dealt out over the blocks, houses taken in order
        std::vector<Item> houses, svcAll;
        for (auto& it : items) (all[it.type].category == "LIVING" ? houses : svcAll).push_back(it);
        SeedShuffle(houses, in.seed, 4); SeedShuffle(svcAll, in.seed, 5);
        // Shops / kindergartens / schools dealt to the blocks in advance (user, 2026-11-29: "norms and stops" - dealt
        // from the middle outwards, all 8 kindergartens of 132 ha stood in the middle blocks, 215 houses past 350 m):
        // each next one to the block whose middle reaches the most block middles no building of its kind reaches yet
        // (0.85 of the norm, Manhattan - the walk goes round the blocks); ties to the block nearer the middle.
        bool dealt[3] = { false, false, false };
        if (blks.size() > 2) for (int k : { 2, 1, 0 }) {     // schools first: the biggest, the hardest to fit
            static const char* kc[3] = { "SHOP", "KINDERGARTEN", "SCHOOL" };
            int n = 0; for (auto& x : svcAll) if (all[x.type].category == kc[k]) ++n;
            if (n < 2) continue;
            auto mid = [&](const Blk& x) { return V2{ (x.u0 + x.u1) / 2, (x.v0 + x.v1) / 2 }; };
            const float R = NormRadius(kc[k]);
            // a building at an edge of block a reaches block b when the middles' distance plus half of both blocks'
            // half-perimeters is within the norm (in-game 250 m blocks: the "neighbour reached" by middles was in fact
            // 500 m off at its far side - 113 houses past the kindergarten norm)
            auto reach = [&](const Blk& a, const Blk& b) {
                V2 ma = mid(a), mb = mid(b);
                float span = 0.5f * ((a.u1 - a.u0 + a.v1 - a.v0) / 2 + (b.u1 - b.u0 + b.v1 - b.v0) / 2);
                return fabsf(ma.u - mb.u) + fabsf(ma.v - mb.v) + span <= 0.9f * R;   // the walk goes round the blocks: a tenth spare
            };
            std::vector<char> cov(blks.size(), 0);
            // blocks no building of the kind reaches after n: one more of the kind each (at most n more) - 3 shops for
            // 4 blocks of 350 m left the 4th block 880 m from a shop
            // the extra ones only reach far blocks: the smallest of the kind (user, 2026-11-30: "not a big department
            // store where a shop does not reach - an ordinary grocery, not big and expensive buildings")
            int nAll = n; Item proto{}; for (auto& x : svcAll) if (all[x.type].category == kc[k]) { proto = x; break; }
            if (int small = PickNormType(in, kc[k], 0.0f); small >= 0) proto = MakeItem(small);
            if (k == 0) for (size_t t = 0; t < all.size(); ++t)     // daily goods within 400 m: a grocery store will do
                if (all[t].id == "shop_grocerystore" && all[t].category == "SHOP" && all[t].workers * all[t].serve > 0) { proto = MakeItem((int)t); break; }
            for (int e = 0; ; ++e) {
                if (e >= nAll) {
                    if (nAll < 3 * n && std::count(cov.begin(), cov.end(), 0) > 0) { svcAll.push_back(proto); ++nAll; } else break;
                }
                int best = -1, bestN = -1, bestSc = 0;
                for (size_t a2 = 0; a2 < blks.size(); ++a2) {
                    V2 m = mid(blks[a2]); int c = 0;
                    for (size_t b2 = 0; b2 < blks.size(); ++b2) if (!cov[b2] && reach(blks[a2], blks[b2])) ++c;
                    // a block that already holds others of the dealt kinds counts as reaching fewer (a school, a
                    // kindergarten and a shop in one block left 3 of 9 schools without room)
                    int load = blks[a2].q[0] + blks[a2].q[1] + blks[a2].q[2];
                    int sc = c * 10 - load * 4;      // reach first; the load only between blocks that reach about as much
                    if (best < 0 || sc > bestSc) { bestSc = sc; bestN = c; best = (int)a2; }    // blocks are sorted from the middle: the first wins a tie
                }
                if (best < 0) break;
                if (bestN == 0) {   // all reached: the rest to the blocks with the fewest of the kind, from the middle
                    for (size_t a2 = 0; a2 < blks.size(); ++a2) if (blks[a2].q[k] < blks[best].q[k]) best = (int)a2;
                }
                ++blks[best].q[k];
                V2 m = mid(blks[best]);
                for (size_t b2 = 0; b2 < blks.size(); ++b2) if (reach(blks[best], blks[b2])) cov[b2] = 1;
            }
            // a big block takes two (one at each end): the building stands at a block edge, 350 x 350 m blocks with
            // one shop each had the far corner 700 m away
            for (auto& x : blks) if ((x.u1 - x.u0) + (x.v1 - x.v0) > 1.6f * NormRadius(kc[k]) && x.q[k] < 2) {
                int add = 2 - x.q[k];
                for (int e = 0; e < add; ++e) svcAll.push_back(proto);
                x.q[k] = 2; nAll += add;
            }
            // kindergartens / schools: more than counted at first - all of them sized to the same places (8 big
            // schools meant for 5 did not fit the blocks: in-game 185-382 houses past the school norm); shops keep
            // their big ones and get small groceries for the far blocks
            if (k != 0 && nAll > n) {
                float places = 0; for (auto& x : svcAll) if (all[x.type].category == kc[k] && !(x.type == proto.type)) places += (float)all[x.type].workers * all[x.type].serve;
                if (int t = PickNormType(in, kc[k], places / nAll); t >= 0)
                    for (auto& x : svcAll) if (all[x.type].category == kc[k]) x = MakeItem(t);
            }
            dealt[k] = true;
            {   std::string at; char buf[48];
                for (auto& x : blks) for (int c = 0; c < x.q[k]; ++c) { snprintf(buf, sizeof buf, " %.0f,%.0f", (x.u0 + x.u1) / 2, (x.v0 + x.v1) / 2); at += buf; }
                Log("plan: %d %s dealt to blocks at%s", nAll, kc[k], at.c_str()); }
        }
        size_t hi = 0;
        int unplacedSvc = 0;
        std::vector<std::pair<V2, int>> forced = in.forceSvc;   // services taking a house slot near a point
        auto inside = [&](float cu, float cv, float w, float d) {
            return PolyContains(bpoly, cu - w / 2, cv - d / 2) && PolyContains(bpoly, cu + w / 2, cv - d / 2) &&
                   PolyContains(bpoly, cu - w / 2, cv + d / 2) && PolyContains(bpoly, cu + w / 2, cv + d / 2) &&
                   PolyContains(bpoly, cu, cv - d / 2) && PolyContains(bpoly, cu, cv + d / 2) &&
                   PolyContains(bpoly, cu - w / 2, cv) && PolyContains(bpoly, cu + w / 2, cv);
        };
        float lastDepth = 0;
        float curB[4] = { -1e9f, 1e9f, -1e9f, 1e9f };      // the block being filled: u0 u1 v0 v1
        float cornerDebt = 0;           // places the corner sections took that are not yet taken off the house queue
        // place one item; side 0 S (back at v=edge, entrance +v), 1 N, 2 W (back at u=edge, entrance +u), 3 E.
        // t = start along the side; returns the frontage used, 0 = did not fit here
        auto putAt = [&](const Item& it0, int side, float edgeCoord, float t, int net, int role, int grp, bool roadOut) -> float {
            const BuildingType& bt = all[it0.type];
            int rot; float F, D;               // frontage along the side, depth across it (raw, no apron)
            if (roadOut) {                     // road connection toward the street behind the row
                V2 want = side == 0 ? V2{ 0, -1 } : side == 1 ? V2{ 0, 1 } : side == 2 ? V2{ -1, 0 } : V2{ 1, 0 };
                rot = -1;
                for (auto& c : bt.conns) if (c.kind == 1 && rot < 0) {
                    float l = hypotf(c.dx, c.dz);
                    for (int rr = 0; rr < 4 && l > 0.01f; ++rr) { V2 n = Turn(rr, c.dx, c.dz); if (n.u * want.u + n.v * want.v > 0.7f * l) { rot = rr; break; } }
                }
                if (rot < 0) roadOut = false;      // no road connection (water / sewage node): placed like a house
            }
            if (roadOut) {
                float eu = (rot & 1) ? bt.sz : bt.sx, ev = (rot & 1) ? bt.sx : bt.sz;   // extents along u / v
                F = side < 2 ? eu : ev; D = side < 2 ? ev : eu;
                D += 2.0f;                       // room for its yard / doors on the courtyard side
            }
            if (!roadOut) {
                // the entrance to the courtyard: it.rot makes it face +v
                rot = (it0.rot + (side == 0 ? 0 : side == 1 ? 2 : side == 2 ? 3 : 1)) & 3;
                float rawF = it0.w - kSide, rawD = it0.d - kApron;      // MakeItem: w along the entrance side
                F = rawF; D = rawD + kApron;
            }
            float rawDepth = roadOut ? D - 2.0f : D - kApron;
            float cu, cv, w, d;
            if (side < 2) { cu = t + F / 2; cv = side == 0 ? edgeCoord + rawDepth / 2 : edgeCoord - rawDepth / 2; w = F; d = rawDepth; }
            else { cv = t + F / 2; cu = side == 2 ? edgeCoord + rawDepth / 2 : edgeCoord - rawDepth / 2; w = rawDepth; d = F; }
            if (!inside(cu, cv, w, d)) return -F;
            // within the block: a block fitted into a crooked outline can be narrower than a deep house turned along
            // its side, which then stood on the street next to it (offline U-shaped outline)
            if (cu - w / 2 < curB[0] - 0.5f || cu + w / 2 > curB[1] + 0.5f || cv - d / 2 < curB[2] - 0.5f || cv + d / 2 > curB[3] + 0.5f) return -F;
            if (busy(cu, cv, w, d) || heightRange(cu, cv, w, d) > in.maxDiff) return -F;
            // clear of the stops on the streets (user screenshot 2026-11-29: a stop on a parallel street stood on a
            // block of flats and a cinema - the game builds neither)
            for (auto& sb : r.buildings) if (sb.stop && fabsf(sb.u - cu) < (sb.w + w) / 2 + 2 && fabsf(sb.v - cv) < (sb.d + d) / 2 + 2) return -F;
            Placed pb{ it0.type, cu, cv, w, d, (rot & 1) != 0 };
            pb.rot = rot;
            SetOrigin(pb, in, r.buildings.size());
            pb.net = (signed char)net; pb.role = (signed char)role; pb.grp = (short)grp;
            r.buildings.push_back(pb);
            lastDepth = std::max(lastDepth, D);
            return F;
        };
        std::deque<Pend> nodeQ;          // utility nodes waiting for a spot in an edge row
        auto wantNodes = [&](float hu, float hv2) {
            if (!sites) return;
            for (int k = 0; k < 4; ++k) {
                if (!in.utilBuild[k] || utilType[k][0] < 0) continue;
                for (size_t s = 0; s < sites[k].size(); ++s) {
                    if (siteDone[k][s] || hypotf(sites[k][s].u - hu, sites[k][s].v - hv2) > 40) continue;
                    siteDone[k][s] = 1;
                    short g = (short)utilGrp[k]++;
                    nodeQ.push_back({ (k == 3 ? PowerRoom(MakeItem(utilType[k][0])) : MakeItem(utilType[k][0])), (signed char)k, 0, g });
                    if (utilType[k][1] >= 0 && (k < 3 ? in.utilChain : (in.powerTrafo && g % trafoOuts == 0))) nodeQ.push_back({ MakeItem(utilType[k][1]), (signed char)k, 1, g });
                }
            }
        };
        // A street-side service may go at this point of a row; a shop / kindergarten / school waits (houses fill the row)
        // while one of its kind stands within 0.6 of its walking norm, so several in one big block spread out
        auto svcHereOk = [&](const Item& x, int side, float edgeCoord, float t, bool fill) {
            if (!all[x.type].needsRoad) return false;
            float R = NormRadius(all[x.type].category);
            if (R > 0) {
                // the second of a kind in a block goes to another side of it, not along the same street (user, 2026-11-30:
                // "far-side service" - two shops of a 350 m block stood on the main street, the far corner 640 m away)
                for (auto& p : r.buildings) {
                    if (all[p.type].category != all[x.type].category) continue;
                    if (p.u < curB[0] - 1 || p.u > curB[1] + 1 || p.v < curB[2] - 1 || p.v > curB[3] + 1) continue;   // another block
                    const float dS = fabsf(p.v - curB[2]), dN = fabsf(curB[3] - p.v), dW = fabsf(p.u - curB[0]), dE = fabsf(curB[1] - p.u);
                    const float m = std::min(std::min(dS, dN), std::min(dW, dE));
                    int ps = m == dS ? 0 : m == dN ? 1 : m == dW ? 2 : 3;
                    if (ps == side) return false;
                }
            }
            if (R <= 0 || !fill || hi >= houses.size()) return true;
            float u = side < 2 ? t : edgeCoord, v = side < 2 ? edgeCoord : t;
            for (auto& p : r.buildings) if (all[p.type].category == all[x.type].category && fabsf(p.u - u) + fabsf(p.v - v) < 0.6f * R) return false;
            return true;
        };
        // one edge row from a to b along the side, leaving the gate free; street-side services and nodes go here
        auto edgeRow = [&](int side, float edgeCoord, float a, float b, float& gate, bool gateFixed, std::vector<Item>& svcHere, bool fill, bool street) -> float {
            float t = a + 1.0f, maxD = 0;
            int fails = 0;
            while (t < b - 6) {
                bool isNode = street && !nodeQ.empty();      // vehicles need the street behind the row
                Item it; int net = -1, role = 0, grp = 0; bool roadOut = false; bool isSvc = false; int forcedIdx = -1;
                if (isNode) { it = nodeQ.front().it; net = nodeQ.front().net; role = nodeQ.front().role; grp = nodeQ.front().grp; roadOut = true; }
                else if (street && std::any_of(svcHere.begin(), svcHere.end(), [&](const Item& x) { return svcHereOk(x, side, edgeCoord, t, fill); })) {
                    auto pos = std::find_if(svcHere.begin(), svcHere.end(), [&](const Item& x) { return svcHereOk(x, side, edgeCoord, t, fill); });
                    std::rotate(svcHere.begin(), pos, pos + 1);       // the street-side service to the front
                    it = svcHere.front(); roadOut = true; isSvc = true;
                }
                else if (fill && hi < houses.size()) {
                    it = houses[hi];
                    // a house slot of a street row near a forced point (houses past a walking norm) takes that service
                    if (street) {
                        float pu = side < 2 ? t : edgeCoord, pv = side < 2 ? edgeCoord : t;
                        for (size_t f = 0; f < forced.size(); ++f)
                            if (fabsf(forced[f].first.u - pu) + fabsf(forced[f].first.v - pv) < 0.35f * NormRadius(all[forced[f].second].category)) {
                                it = MakeItem(forced[f].second); roadOut = true; forcedIdx = (int)f; break;
                            }
                    }
                }
                else break;
                float Fguess = roadOut ? std::max(all[it.type].sx, all[it.type].sz) : it.w - kSide;
                if (t < gate + 7 && t + Fguess > gate - 7) {
                    // the gate moves into the gap before this building (only a stop's gate stays where it is)
                    if (!gateFixed && t + 7 < b) { gate = t + 6; t = gate + 7; continue; }
                    t = gate + 7; continue;
                }
                if (t + Fguess > b) {
                    if (isNode) { nodeQ.pop_front(); ++unplacedSvc; continue; }
                    if (isSvc) break;
                    break;
                }
                lastDepth = 0;
                float used = putAt(it, side, edgeCoord, t, net, role, grp, roadOut);
                if (used <= 0) {
                    if (used == 0 && forcedIdx >= 0) { forced.erase(forced.begin() + forcedIdx); continue; }
                    if (used == 0) { if (isNode) { nodeQ.pop_front(); ++unplacedSvc; } else if (isSvc) { svcHere.erase(svcHere.begin()); ++unplacedSvc; } else ++hi; continue; }
                    t += 6; if (++fails > 200) break; continue;
                }
                maxD = std::max(maxD, lastDepth);
                const Placed& pb = r.buildings.back();
                if (isNode) nodeQ.pop_front();
                else if (isSvc) { if (getenv("SVCLOG")) Log("svc edge %s side %d at %.0f %.0f", all[pb.type].id.c_str(), side, pb.u, pb.v); svcHere.erase(svcHere.begin()); }
                else if (forcedIdx >= 0) forced.erase(forced.begin() + forcedIdx);
                else { ++hi; wantNodes(pb.u, pb.v); }
                t += used + (in.perimeter && !isSvc && !isNode ? 1.0f : gap);   // perimeter block: houses end to end (user's reference plans)
            }
            return maxD;
        };
        // strips inside the courtyard: rows along u, footpath in the middle running the full width to the ring
        float lastStripTop = 0;
        auto courtyard = [&](float cu0, float cu1, float cv0, float cv1, std::vector<Item>& svcHere, bool fill) {
            float v = cv0;
            while (true) {
                // a service too deep for what is left of the courtyard goes on to the next block
                for (size_t k = 0; k < svcHere.size();) {
                    // (and a second shop / kindergarten / school of a big block: one of its kind already stands near, the
                    // courtyard has no street for its driveway - it waits for an edge row of another block)
                    bool nearSame = false;
                    if (float R = NormRadius(all[svcHere[k].type].category); R > 0 && fill && hi < houses.size())
                        for (auto& p : r.buildings) if (all[p.type].category == all[svcHere[k].type].category && fabsf(p.u - (cu0 + cu1) / 2) + fabsf(p.v - v) < 0.6f * R) { nearSame = true; break; }
                    if (nearSame || svcHere[k].d + band > cv1 - v || svcHere[k].w > cu1 - cu0) { svcAll.push_back(svcHere[k]); svcHere.erase(svcHere.begin() + k); }
                    else ++k;
                }
                // the deepest of the next items decides the strip
                float depth = 0;
                for (auto& s : svcHere) depth = std::max(depth, s.d);
                for (size_t k = hi; k < houses.size() && k < hi + 8 && fill; ++k) depth = std::max(depth, houses[k].d);
                if (depth <= 0) break;
                float h = 2 * depth + band;
                bool two = v + h <= cv1, one = !two && v + depth + band <= cv1;
                if (!two && !one) break;
                float pathV = v + depth + band / 2;
                int placedHere = 0;
                for (int row = 0; row < (two ? 2 : 1); ++row) {
                    float u = cu0 + 1;
                    int fails = 0;
                    while (true) {
                        Item it; bool isSvc = false;
                        if (!svcHere.empty()) { it = svcHere.front(); isSvc = true; }
                        else if (fill && hi < houses.size()) it = houses[hi];
                        else break;
                        if (it.d > depth + 0.01f) { if (isSvc) { svcHere.push_back(svcHere.front()); svcHere.erase(svcHere.begin()); if (++fails > 8) break; continue; } break; }
                        if (u + it.w > cu1) break;
                        float cu = u + it.w / 2, fd = it.d - kApron;
                        float cv = row == 0 ? pathV - band / 2 - kApron - fd / 2 : pathV + band / 2 + kApron + fd / 2;
                        float w = it.w - kSide;
                        if (!inside(cu, cv, w, fd) || busy(cu, cv, w, fd) || heightRange(cu, cv, w, fd) > in.maxDiff) { u += 6; if (++fails > 200) break; continue; }
                        Placed pb{ it.type, cu, cv, w, fd, it.rotated };
                        pb.rot = (it.rot + (row == 0 ? 0 : 2)) & 3;
                        if (all[it.type].needsRoad) {      // a road connection looks along the strip toward the nearer ring side
                            for (auto& c : all[it.type].conns) if (c.kind == 1) {
                                float want = (cu - cu0 < cu1 - cu) ? -1.0f : 1.0f;
                                if (Turn(pb.rot, c.dx, c.dz).u * want < 0 && fabsf(Turn(pb.rot, c.dx, c.dz).u) > 0.5f) pb.rot = (pb.rot + 2) & 3;
                                break;
                            }
                        }
                        SetOrigin(pb, in, r.buildings.size());
                        r.buildings.push_back(pb); ++placedHere;
                        if (isSvc && getenv("SVCLOG")) Log("svc court %s at %.0f %.0f", all[pb.type].id.c_str(), pb.u, pb.v);
                        if (isSvc) svcHere.erase(svcHere.begin()); else ++hi;
                        u += it.w + gap;
                    }
                }
                if (placedHere) r.paths.push_back({ cu0 - 3, pathV, cu1 + 3, pathV });
                v += (two ? h : depth + band) + gap;
                if (placedHere) lastStripTop = v;
            }
        };
        for (size_t bi = 0; bi < blks.size(); ++bi) {
            // houses used up, a shop / kindergarten / school still to place: the next block is the one nearest the house
            // worst served by that kind (the blocks go outward from the middle, so the services held back by the walking
            // norm used to land side by side in the next empty ring - in-game 6000 residents: 83 houses past the shop norm)
            if (hi >= houses.size() && !svcAll.empty() && bi + 1 < blks.size()) {
                const std::string* cat = nullptr;
                for (auto& x : svcAll) if (NormRadius(all[x.type].category) > 0) { cat = &all[x.type].category; break; }
                float tu = 0, tv = 0, worst = -1;
                if (cat) for (auto& h : r.buildings) {
                    if (all[h.type].category != "LIVING") continue;
                    float d = 1e9f;
                    for (auto& s : r.buildings) if (all[s.type].category == *cat) d = std::min(d, fabsf(h.u - s.u) + fabsf(h.v - s.v));
                    if (d > worst) { worst = d; tu = h.u; tv = h.v; }
                }
                if (worst > NormRadius(cat ? *cat : std::string())) {
                    auto dist = [&](const Blk& x) { return hypotf((x.u0 + x.u1) / 2 - tu, (x.v0 + x.v1) / 2 - tv); };
                    auto best = std::min_element(blks.begin() + bi, blks.end(), [&](const Blk& x, const Blk& y) { return dist(x) < dist(y); });
                    std::rotate(blks.begin() + bi, best, best + 1);
                }
            }
            const Blk& b = blks[bi];
            curB[0] = b.u0; curB[1] = b.u1; curB[2] = b.v0; curB[3] = b.v1;
            bool fill = hi < houses.size();
            if (!fill && svcAll.empty()) break;
            // services of this block: one of each kind (never two schools side by side); once the houses are used
            // up, all that is left
            std::vector<Item> svc;
            for (size_t k = 0; k < svcAll.size();) {
                bool have = false;
                if (int ni = NormIndex(all[svcAll[k].type].category.c_str()); ni >= 0 && dealt[ni] && fill) {
                    int cnt = 0; for (auto& x : svc) if (all[x.type].category == all[svcAll[k].type].category) ++cnt;
                    if (cnt < b.q[ni]) { svc.push_back(svcAll[k]); svcAll.erase(svcAll.begin() + k); } else ++k;
                    continue;
                }
                {   // a big block takes more of a kind with a walking norm: one per norm radius of its half-perimeter
                    // (blocks of 350 x 350 m held one shop at the corner by the middle; the far corner was 600 m away)
                    float R = NormRadius(all[svcAll[k].type].category);
                    int lim = R > 0 ? std::max(1, (int)((b.u1 - b.u0 + b.v1 - b.v0) / R + 0.5f)) : 1, cnt = 0;
                    for (auto& x : svc) if (all[x.type].category == all[svcAll[k].type].category) ++cnt;
                    have = cnt >= lim;
                }
                // Soviet norm (SNiP II-60-75): a kind is not repeated while one already stands within its walking
                // radius of this block's middle, so schools / kindergartens / shops spread to cover the whole area
                if (!have && fill) {
                    float R = NormRadius(all[svcAll[k].type].category);
                    float bu = (b.u0 + b.u1) / 2, bv = (b.v0 + b.v1) / 2;
                    if (R > 0) for (auto& p : r.buildings)
                        if (all[p.type].category == all[svcAll[k].type].category && fabsf(p.u - bu) + fabsf(p.v - bv) < 0.6f * R) { have = true; break; }
                }
                // houses used up: still one of each kind per block, so the next one goes where it is needed most
                if (!have || (!fill && NormRadius(all[svcAll[k].type].category) <= 0)) { svc.push_back(svcAll[k]); svcAll.erase(svcAll.begin() + k); } else ++k;
            }
            // gates: middle of each side, or at a stop standing on that side's street
            float gS = (b.u0 + b.u1) / 2, gN = gS, gW = (b.v0 + b.v1) / 2, gE = gW;
            float stopEdgeS = 0, stopEdgeN = 0; bool stopS = false, stopN = false;
            for (auto& st : r.buildings) if (st.stop && st.u > b.u0 + 15 && st.u < b.u1 - 15) {
                if (b.sS && fabsf(b.sv - roadV) < 0.01f && fabsf(st.ov - b.sv) < 1) { gS = st.u; stopS = true; stopEdgeS = st.v + st.d / 2 + 1; }
                if (b.sN && fabsf(b.nv - roadV) < 0.01f && fabsf(st.ov - b.nv) < 1) { gN = st.u; stopN = true; stopEdgeN = st.v - st.d / 2 - 1; }
            }
            // edge rows: street-side services and nodes go in the row facing the main street first
            const bool stS = (b.sS || b.oS) && !b.fS, stN = (b.sN || b.oN) && !b.fN, stW = (b.sW || b.oW) && !b.fW, stE = (b.sE || b.oE) && !b.fE;
            // Corner sections (user, 2026-11-30: "corner sections"): in a perimeter block an L-shaped house of the
            // chosen ones stands in each corner where two street sides meet, its empty quadrant towards the courtyard;
            // the edge rows start after it. cw[c] / cd[c] = its extent along u / v (SW, SE, NW, NE).
            float cw[4] = { 0, 0, 0, 0 }, cd[4] = { 0, 0, 0, 0 };
            if (in.perimeter && fill) {
                const bool cornerOk[4] = { stS && stW, stS && stE, stN && stW, stN && stE };
                const float su[4] = { -1, 1, -1, 1 }, sv[4] = { -1, -1, 1, 1 };
                for (int c = 0; c < 4; ++c) {
                    if (!cornerOk[c] || hi >= houses.size()) continue;
                    if (in.cornerType < 0 || !all[in.cornerType].lshape) break;
                    const BuildingType& t = all[in.cornerType];
                    int rot = -1;
                    for (int q = 0; q < 4; ++q) { V2 e = Turn(q, t.lex, t.lez); if (e.u * -su[c] > 0.5f && e.v * -sv[c] > 0.5f) { rot = q; break; } }
                    if (rot < 0) continue;
                    float w = (rot & 1) ? t.sz : t.sx, d = (rot & 1) ? t.sx : t.sz;
                    float cu = su[c] < 0 ? b.u0 + inset + w / 2 : b.u1 - inset - w / 2, cv = sv[c] < 0 ? b.v0 + inset + d / 2 : b.v1 - inset - d / 2;
                    if (!inside(cu, cv, w, d) || busy(cu, cv, w, d) || heightRange(cu, cv, w, d) > in.maxDiff) continue;
                    bool clash = false;
                    for (auto& o : r.buildings) if (fabsf(o.u - cu) < (o.w + w) / 2 && fabsf(o.v - cv) < (o.d + d) / 2) clash = true;
                    if (clash) continue;
                    Placed pb{ in.cornerType, cu, cv, w, d, (rot & 1) != 0 };
                    pb.rot = rot; SetOrigin(pb, in, r.buildings.size());
                    r.buildings.push_back(pb); wantNodes(pb.u, pb.v);
                    // it takes the place of as many residents from the end of the queue (the plan keeps its total)
                    cornerDebt += (float)t.capacity;
                    while (houses.size() > hi + 1 && cornerDebt >= (float)all[houses.back().type].capacity) { cornerDebt -= (float)all[houses.back().type].capacity; houses.pop_back(); }
                    cw[c] = w + inset + 1; cd[c] = d + inset + 1;
                    static int nLog = 0; if (nLog++ < 6) Log("plan: corner section %s at %.0f %.0f, turn %d", t.id.c_str(), cu, cv, rot);
                }
            }
            float dS = edgeRow(0, b.v0, b.u0 + cw[0], b.u1 - cw[1], gS, stopS, svc, fill, stS);
            float dN = edgeRow(1, b.v1, b.u0 + cw[2], b.u1 - cw[3], gN, stopN, svc, fill, stN);
            dS = std::max(dS, std::max(cd[0], cd[1]) - inset); dN = std::max(dN, std::max(cd[2], cd[3]) - inset);
            float wv0 = b.v0 + std::max(dS, 4.0f) + 2, wv1 = b.v1 - std::max(dN, 4.0f) - 2;
            float wW0 = std::max(wv0, b.v0 + cd[0] + 1), wW1 = std::min(wv1, b.v1 - cd[2] - 1);
            float wE0 = std::max(wv0, b.v0 + cd[1] + 1), wE1 = std::min(wv1, b.v1 - cd[3] - 1);
            float dW = wW1 - wW0 > 20 ? edgeRow(2, b.u0, wW0, wW1, gW, false, svc, fill, stW) : 0;
            float dE = wE1 - wE0 > 20 ? edgeRow(3, b.u1, wE0, wE1, gE, false, svc, fill, stE) : 0;
            dW = std::max(dW, std::max(cw[0], cw[2]) - inset); dE = std::max(dE, std::max(cw[1], cw[3]) - inset);
            // the ring
            float rv0 = b.v0 + std::max(dS, 0.0f) + 1.5f, rv1 = b.v1 - std::max(dN, 0.0f) - 1.5f;
            float ru0 = b.u0 + std::max(dW, 0.0f) + 1.5f, ru1 = b.u1 - std::max(dE, 0.0f) - 1.5f;
            if (dS + dN + dW + dE <= 0) { for (auto& x : svc) svcAll.push_back(x); continue; }
            if (ru1 - ru0 > 8 && rv1 - rv0 > 8) {
                r.paths.push_back({ ru0, rv0, ru1, rv0 }); r.paths.push_back({ ru1, rv0, ru1, rv1 });
                r.paths.push_back({ ru1, rv1, ru0, rv1 }); r.paths.push_back({ ru0, rv1, ru0, rv0 });
            }
            // gates to the streets
            // A gate runs straight to its street's axis where that street really passes (a street of a concave outline
            // or one cut short by the ring may not reach the gate's line: the gate slides along the ring path to where
            // it does); an outer side runs to the ring road's axis.
            auto streetAt = [&](bool horiz, float at, float along) {
                for (auto& rd : r.roads) {
                    if (rd.curve) continue;
                    if (horiz ? (fabsf(rd.v1 - at) < 0.01f && fabsf(rd.v2 - at) < 0.01f && along > std::min(rd.u1, rd.u2) + 6 && along < std::max(rd.u1, rd.u2) - 6)
                              : (fabsf(rd.u1 - at) < 0.01f && fabsf(rd.u2 - at) < 0.01f && along > std::min(rd.v1, rd.v2) + 6 && along < std::max(rd.v1, rd.v2) - 6)) return true;
                }
                return false;
            };
            auto gateTo = [&](int side, float g, float from, float streetCoord, bool street, bool outer, float stopEdge, bool stop) {
                bool horiz = side < 2;                          // S / N gates run along v to a street along u
                float lo = horiz ? ru0 + 4 : rv0 + 4, hi2 = horiz ? ru1 - 4 : rv1 - 4, sgn = (side == 0 || side == 2) ? -1.0f : 1.0f;
                for (int k = 0; k < 200; ++k) {
                    float x = g + (k % 2 ? 1 : -1) * (float)((k + 1) / 2) * 3.0f;
                    if (x < lo || x > hi2) continue;
                    float to;
                    if (stop && k == 0) to = stopEdge;
                    else if (street) { if (!streetAt(horiz, streetCoord, x)) continue; to = streetCoord; }
                    else if (outer) {
                        float t = horiz ? RayToPoly(lanePoly, x, from, 0, sgn) : RayToPoly(lanePoly, from, x, sgn, 0);
                        if (t < 0 || t > 90) continue;
                        to = from + sgn * t;
                    } else return;
                    bool hit = false;            // not along a wall (the game refuses a path in a building's apron)
                    for (auto& o : r.buildings) {
                        float ou = horiz ? o.u : o.v, ow = horiz ? o.w : o.d, ov = horiz ? o.v : o.u, od = horiz ? o.d : o.w;
                        if (fabsf(ou - x) < ow / 2 + 3.0f && ov + od / 2 > std::min(from, to) + 0.5f && ov - od / 2 < std::max(from, to) - 0.5f) { hit = true; break; }
                    }
                    if (hit) continue;
                    if (horiz) r.paths.push_back({ x, from, x, to }); else r.paths.push_back({ from, x, to, x });
                    return;
                }
            };
            if (b.sS || b.oS) gateTo(0, gS, rv0, b.sv, b.sS, b.oS, stopEdgeS, stopS);
            if (b.sN || b.oN) gateTo(1, gN, rv1, b.nv, b.sN, b.oN, stopEdgeN, stopN);
            if (b.sW || b.oW) gateTo(2, gW, ru0, b.wu, b.sW, b.oW, 0, false);
            if (b.sE || b.oE) gateTo(3, gE, ru1, b.eu, b.sE, b.oE, 0, false);
            // the courtyard
            if (ru1 - ru0 > 30 && rv1 - rv0 > 30) {
                size_t nb0 = r.buildings.size(), np0 = r.paths.size();
                lastStripTop = 0;
                // perimeter block (user, 2026-11-30: "the well is empty - put houses there, or schools and other services
                // that need no road"): the courtyard first takes the services that need no vehicles (from those still
                // waiting, norm kinds stay with the blocks they were dealt to), then houses like any courtyard
                if (in.perimeter) for (size_t k = 0; k < svcAll.size();) {
                    const BuildingType& bt = all[svcAll[k].type];
                    if (!bt.needsRoad && NormRadius(bt.category) <= 0) { svc.push_back(svcAll[k]); svcAll.erase(svcAll.begin() + k); } else ++k;
                }
                courtyard(ru0 + 3, ru1 - 3, rv0 + 3, rv1 - 3, svc, fill);
                // the strips sit at the bottom of the courtyard: centre them, the spare height becomes two narrow lawns
                // along the ring instead of one wide empty band
                float spare = lastStripTop > 0 ? (rv1 - 3) - (lastStripTop - gap) : 0;
                if (spare > 2) {
                    float sh = spare / 2;
                    bool ok = true;
                    for (size_t k = nb0; k < r.buildings.size() && ok; ++k) {
                        const Placed& p = r.buildings[k];
                        if (!inside(p.u, p.v + sh, p.w, p.d) || busy(p.u, p.v + sh, p.w, p.d)) ok = false;
                    }
                    if (ok) {
                        for (size_t k = nb0; k < r.buildings.size(); ++k) { r.buildings[k].v += sh; r.buildings[k].ov += sh; }
                        for (size_t k = np0; k < r.paths.size(); ++k) { r.paths[k].v1 += sh; r.paths[k].v2 += sh; }
                    }
                }
            }
            for (auto& x : svc) svcAll.push_back(x);       // did not fit: the next block takes it
        }
        r.unplaced = (int)(houses.size() - hi) + unplacedSvc + (int)svcAll.size();
    }

    // the last node of a pipe network hangs on the previous switch, so its own switch is not needed
    {
        int lastGrp[4] = { -1, -1, -1, -1 };
        for (auto& b : r.buildings) if (b.net >= 0 && b.role == 0) lastGrp[b.net] = std::max(lastGrp[b.net], (int)b.grp);
        r.buildings.erase(std::remove_if(r.buildings.begin(), r.buildings.end(), [&](const Placed& b) {
            return b.net >= 0 && b.net < 3 && b.role == 1 && b.grp >= lastGrp[b.net]; }), r.buildings.end());
        for (int k = 0; k < 4; ++k) r.utilNodes[k].clear();
        for (auto& b : r.buildings) if (b.net >= 0 && b.role == 0) r.utilNodes[b.net].push_back({ b.u, b.v });
    }

    // Safety net (user, 2026-11-29: "in places one object runs onto another - the game will not build that"): a
    // building whose footprint overlaps one placed before it (more than 1 m into it) is left out; stops stay.
    {
        std::vector<Placed> keep; int dropped = 0;
        for (auto& b : r.buildings) {
            bool hit = false;
            if (!b.stop) for (auto& o : keep)
                if (fabsf(o.u - b.u) < (o.w + b.w) / 2 - 1 && fabsf(o.v - b.v) < (o.d + b.d) / 2 - 1) { hit = true; break; }
            if (hit) { ++dropped; ++r.unplaced; Log("plan: '%s' at u %.0f v %.0f overlaps another building - left out", all[b.type].id.c_str(), b.u, b.v); continue; }
            keep.push_back(b);
        }
        if (dropped) r.buildings.swap(keep);
    }
    // Connections: a footpath from every building's footpath entrance to the nearest footpath, and a driveway from
    // the road connection of buildings that need vehicles to the nearest street. A search on a 2 m grid with a
    // price on turns keeps the lines straight and out of the buildings.
    {
        const float cell = 2.0f, gu = minU - 12, gv = minV - 12;
        const int W = (int)((maxU - minU + 24) / cell) + 1, H = (int)((maxV - minV + 24) / cell) + 1;
        const size_t nBase = r.paths.size();
        std::vector<unsigned char> block, goal, slow;
        std::vector<float> dist; std::vector<int> parent, touched;
        bool gridOk = (long long)W * H <= 4000000;   // ~4 km x 4 km at 2 m: about 130 MB while it runs
        auto ci = [&](float u) { return std::clamp((int)floorf((u - gu) / cell), 0, W - 1); };
        auto cj = [&](float v) { return std::clamp((int)floorf((v - gv) / cell), 0, H - 1); };
        auto mark = [&](std::vector<unsigned char>& a, unsigned char bit, float u1, float v1, float u2, float v2) {
            int i1 = ci(std::min(u1, u2)), i2 = ci(std::max(u1, u2)), j1 = cj(std::min(v1, v2)), j2 = cj(std::max(v1, v2));
            for (int j = j1; j <= j2; ++j) for (int i = i1; i <= i2; ++i) a[(size_t)j * W + i] |= bit;
        };
        if (gridOk) {
            block.assign((size_t)W * H, 0); goal = block; slow = block;
            dist.assign((size_t)W * H * 4, 1e9f); parent.assign((size_t)W * H * 4, -1);
            for (auto& b : r.buildings) {
                mark(block, 1 | 4, b.u - b.w / 2 - 1, b.v - b.d / 2 - 1, b.u + b.w / 2 + 1, b.v + b.d / 2 + 1);     // 4 = shut for pipes too
                mark(block, 2, b.u - b.w / 2 - 5, b.v - b.d / 2 - 5, b.u + b.w / 2 + 5, b.v + b.d / 2 + 5);   // a road is 8 m wide: its axis keeps 4 m + 1 m off
            }
            for (auto& p : r.paths) { mark(goal, 1, p.u1, p.v1, p.u2, p.v2); mark(slow, 1, p.u1, p.v1, p.u2, p.v2); }
            for (auto& rd : r.roads) {
                mark(goal, 2, rd.u1, rd.v1, rd.u2, rd.v2);
                if (fabsf(rd.u1 - rd.u2) < 0.01f) mark(block, 1, rd.u1 - rd.width / 2 + 0.5f, rd.v1, rd.u1 + rd.width / 2 - 0.5f, rd.v2);
                else mark(block, 1, rd.u1, rd.v1 - rd.width / 2 + 0.5f, rd.u2, rd.v1 + rd.width / 2 - 0.5f);    // nobody walks on the roadway
            }
        }
        const int du[4] = { 1, 0, -1, 0 }, dv[4] = { 0, 1, 0, -1 };
        // mode 0 = footpath, 1 = driveway, 2 = utility line to the cell marked 4 in goal (may cross paths and roads); returns the price of the line, < 0 = no way
        auto route = [&](V2 p, V2 n, int mode, const Placed& own, std::vector<V2>& out) {
            const unsigned char bit = mode == 2 ? 4 : mode ? 2 : 1;
            const float infl = (mode == 1 ? 5.0f : 1.0f) + cell;
            int dir = fabsf(n.u) >= fabsf(n.v) ? (n.u > 0 ? 0 : 2) : (n.v > 0 ? 1 : 3);
            V2 q = p; float walked = 0;         // straight out of the own building first
            while (fabsf(q.u - own.u) < own.w / 2 + infl && fabsf(q.v - own.v) < own.d / 2 + infl) {
                q.u += du[dir] * 1.0f; q.v += dv[dir] * 1.0f; walked += 1;
                if (walked > 60) return -1.0f;
            }
            int si = ci(q.u), sj = cj(q.v);
            if (block[(size_t)sj * W + si] & bit) return -1.0f;
            typedef std::pair<float, int> QE;
            std::priority_queue<QE, std::vector<QE>, std::greater<QE>> pq;
            int start = (sj * W + si) * 4 + dir, found = -1, pops = 0;
            dist[start] = 0; parent[start] = -1; touched.push_back(start); pq.push({ 0.0f, start });
            while (!pq.empty() && pops++ < (mode == 2 ? 600000 : 40000)) {
                QE e = pq.top(); pq.pop();
                if (e.first > dist[e.second]) continue;
                int c = e.second / 4, d = e.second % 4, i = c % W, j = c / W;
                if (goal[c] & bit) { found = e.second; break; }
                if (e.first > (mode == 2 ? 900 : 260)) break;
                for (int nd = 0; nd < 4; ++nd) {
                    if (nd == (d + 2) % 4) continue;
                    int ni = i + du[nd], nj = j + dv[nd];
                    if (ni < 0 || nj < 0 || ni >= W || nj >= H) continue;
                    int nc = nj * W + ni;
                    if (block[nc] & bit) continue;
                    float cost = e.first + 1 + (nd != d ? 6 : 0) + (mode == 1 && (slow[nc] & 1) ? 12 : 0);
                    int ns = nc * 4 + nd;
                    if (cost < dist[ns]) {
                        if (dist[ns] > 1e8f) touched.push_back(ns);
                        dist[ns] = cost; parent[ns] = e.second; pq.push({ cost, ns });
                    }
                }
            }
            float price = -1;
            if (found >= 0) {
                price = dist[found] + walked / cell;
                std::vector<V2> cells;
                for (int s = found; s >= 0; s = parent[s]) { int c = s / 4; cells.push_back({ gu + (c % W + 0.5f) * cell, gv + (c / W + 0.5f) * cell }); }
                std::reverse(cells.begin(), cells.end());
                std::vector<V2> corner;         // keep the corners only
                for (size_t k = 0; k < cells.size(); ++k) {
                    if (k > 0 && k + 1 < cells.size() &&
                        ((cells[k - 1].u == cells[k].u && cells[k].u == cells[k + 1].u) || (cells[k - 1].v == cells[k].v && cells[k].v == cells[k + 1].v))) continue;
                    corner.push_back(cells[k]);
                }
                // the first leg leaves the connection point exactly along its direction
                bool alongU = dir == 0 || dir == 2;
                if (alongU) corner[0].v = p.v; else corner[0].u = p.u;
                if (corner.size() > 1 && (alongU ? corner[1].v == cells[0].v : corner[1].u == cells[0].u)) { if (alongU) corner[1].v = p.v; else corner[1].u = p.u; }
                out.clear(); out.push_back(p);
                for (auto& c : corner) out.push_back(c);
                if (mode < 2) {
                // the last leg ends exactly on the footpath / street it reached
                V2& last = out.back(); const V2 prev = out[out.size() - 2];
                float best = 1e9f; V2 hit = last; bool horiz = true;
                auto consider = [&](float u1, float v1, float u2, float v2) {
                    float cu = std::clamp(last.u, std::min(u1, u2), std::max(u1, u2)), cv = std::clamp(last.v, std::min(v1, v2), std::max(v1, v2));
                    float dd = fabsf(cu - last.u) + fabsf(cv - last.v);
                    if (dd < best) { best = dd; hit = { cu, cv }; horiz = fabsf(u2 - u1) >= fabsf(v2 - v1); }
                };
                if (mode) for (auto& rd : r.roads) consider(rd.u1, rd.v1, rd.u2, rd.v2);
                else for (size_t k = 0; k < nBase; ++k) consider(r.paths[k].u1, r.paths[k].v1, r.paths[k].u2, r.paths[k].v2);
                bool legVertical = fabsf(last.v - prev.v) >= fabsf(last.u - prev.u);
                if (horiz && legVertical) last = { prev.u, hit.v };
                else if (!horiz && !legVertical) last = { hit.u, prev.v };
                else last = hit;
                }
            }
            for (int s : touched) { dist[s] = 1e9f; parent[s] = -1; }
            touched.clear();
            return price;
        };
        std::vector<PathSeg> extra;
        std::vector<V2> axisPts;                // where entrance links end on a street axis
        std::vector<PathSeg> noCross;           // links that may not cross (too near a junction): the crossing they would have had
        std::vector<size_t> crossAt;            // village crossings in extra: link end (near kerb) -> just past the far kerb
        for (auto& b : r.buildings) {
            const BuildingType& t = all[b.type];
            for (int mode = 0; mode < 2; ++mode) {
                if (mode == 1 && (!t.needsRoad || b.stop)) continue;
                if (in.layout == 2 && in.straightLinks && mode == 0 && !b.stop) {
                    // village: the entrance faces its street, so the footpath is one straight piece from the entrance
                    // to just inside the road's edge (the game joins a footpath that touches the road)
                    bool done = false;
                    for (auto& c : t.conns) {
                        if (c.kind != 0 || SharedWithRoad(t, c)) continue;
                        V2 o = PlacedTurn(b, c.x, c.z); o.u += b.ou; o.v += b.ov;
                        V2 n = PlacedTurn(b, c.dx, c.dz); float nl = hypotf(n.u, n.v);
                        if (nl < 0.01f) continue;
                        n.u /= nl; n.v /= nl;
                        float bestT = 1e9f, crossT = 0;
                        const void* target = nullptr;     // the street the entrance faces
                        for (auto& rd : r.roads) {
                            float r2u = rd.u2 - rd.u1, r2v = rd.v2 - rd.v1, den = n.u * r2v - n.v * r2u;
                            if (fabsf(den) < 1e-6f) continue;
                            float tt = ((rd.u1 - o.u) * r2v - (rd.v1 - o.v) * r2u) / den, q = ((rd.u1 - o.u) * n.v - (rd.v1 - o.v) * n.u) / den;
                            if (tt <= 0 || tt > 40 || q < 0 || q > 1) continue;
                            float sn = std::max(0.3f, fabsf(den) / std::max(0.01f, hypotf(r2u, r2v)));
                            float nearT = tt - (rd.width / 2 + in.linkEndOff) / sn;   // 2 m off the planned edge: ending on the road or at its edge is refused
                            if (nearT < bestT) { bestT = nearT; crossT = tt + (rd.width / 2 + in.linkEndOff) / sn; target = &rd; }
                        }
                        if (bestT > 5.5f && bestT < 40) {
                            extra.push_back({ o.u, o.v, o.u + n.u * bestT, o.v + n.v * bestT });
                            // ...and on across the street to the pavement on the far side: a footpath that only reaches a
                            // road is not joined to it, one that crosses it gets a crossing and joins the road network
                            // (DistrictPlanner.jointest, v0.43.0: road lists grew only for the crossing footpath)
                            bool nearJunction = false;          // a crossing within 14 m of another street's axis runs into the crossroads
                            {   float cu = o.u + n.u * (bestT + crossT) / 2, cv = o.v + n.v * (bestT + crossT) / 2;
                                for (auto& rd : r.roads) {
                                    float du = rd.u2 - rd.u1, dv = rd.v2 - rd.v1, l2 = du * du + dv * dv;
                                    if (l2 < 1) continue;
                                    float along = fabsf(du * n.u + dv * n.v) / sqrtf(l2);   // ~1 = this street runs along the link: the cross street
                                    if (along < 0.7f) continue;
                                    float t = std::clamp(((cu - rd.u1) * du + (cv - rd.v1) * dv) / l2, 0.0f, 1.0f);
                                    if (hypotf(rd.u1 + du * t - cu, rd.v1 + dv * t - cv) < 4 + rd.width / 2) nearJunction = true;   // 12 + w/2 tried 2026-11-28: unjoined entrances 12 -> 26 in game
                                }
                            }
                            // v0.96: the link runs on to the street's axis and ends there - the game cuts the finished street
                            // at that point and joins the footpath (the gap repair always did this; in-game 2026-11-28 the
                            // crossings left ~75 dead ends past the far kerb and the game refused half of them). Not within
                            // 12 m of a street piece end / junction or of a stop.
                            if (in.axisLinks) {
                              const float tt = (bestT + crossT) / 2;
                              // the point straight ahead first, then shifted along the street up to 7 m either way (a house
                              // next to a junction: a slanted link instead of a crossing the game refuses)
                              std::vector<V2> tryPts;        // straight ahead, a neighbour's point within 8 m (two links share a
                              const V2 ahead{ o.u + n.u * tt, o.v + n.v * tt };   // node), then shifted along the street
                              tryPts.push_back(ahead);
                              {   std::vector<V2> nearPts;
                                  for (auto& ap : axisPts) if (hypotf(ap.u - ahead.u, ap.v - ahead.v) < 10.5f) nearPts.push_back(ap);
                                  std::sort(nearPts.begin(), nearPts.end(), [&](const V2& x, const V2& y) { return hypotf(x.u - ahead.u, x.v - ahead.v) < hypotf(y.u - ahead.u, y.v - ahead.v); });
                                  tryPts.insert(tryPts.end(), nearPts.begin(), nearPts.end());
                              }
                              for (float sh : { 3.5f, -3.5f, 7.0f, -7.0f, 10.5f, -10.5f }) tryPts.push_back({ ahead.u - n.v * sh, ahead.v + n.u * sh });
                              for (const V2& tp : tryPts) {
                                float au = tp.u, av = tp.v;
                                const float sh = hypotf(au - ahead.u, av - ahead.v);
                                bool okAxis = true;
                                for (auto& rd : r.roads) {
                                    if (hypotf(rd.u1 - au, rd.v1 - av) < 14.0f || hypotf(rd.u2 - au, rd.v2 - av) < 14.0f) { okAxis = false; break; }
                                    float du = rd.u2 - rd.u1, dv = rd.v2 - rd.v1, l2 = du * du + dv * dv;
                                    if (l2 < 1) continue;
                                    if (&rd == target && sh < 0.1f) continue;     // a slanted ring piece is the street itself, not a cross one
                                    if (fabsf(du * n.u + dv * n.v) / sqrtf(l2) < 0.7f) continue;     // only cross streets
                                    float t = std::clamp(((au - rd.u1) * du + (av - rd.v1) * dv) / l2, 0.0f, 1.0f);
                                    if (hypotf(rd.u1 + du * t - au, rd.v1 + dv * t - av) < 14.0f) { okAxis = false; break; }   // 14 m from the cross street axis: the game joined at 10.4 m, but the user sees such a link as one into the junction (2026-11-29)
                                }
                                for (auto& dr : r.drives) if (hypotf(dr.u1 - au, dr.v1 - av) < 10.5f || hypotf(dr.u2 - au, dr.v2 - av) < 10.5f) okAxis = false;
                                // another link's point on the axis: the same point (opposite house) or 8 m away at least - the
                                // game cuts the street at each one and refuses a piece shorter than ~6 m (in-game: all 7
                                // links that did not join ended 4 m from a neighbour's point)
                                for (auto& ap : axisPts) { float d = hypotf(ap.u - au, ap.v - av); if (d > 0.5f && d < 10.5f) okAxis = false; }   // in game: 8.9 m from a node refused, 10.4 m joined
                                // not on an arc of the ring (the straight intersection is not on the curve)
                                for (auto& rd : r.roads) if (rd.curve && hypotf((rd.u1 + rd.u2) / 2 - au, (rd.v1 + rd.v2) / 2 - av) < hypotf(rd.u2 - rd.u1, rd.v2 - rd.v1)) okAxis = false;
                                for (auto& sb : r.buildings) if (sb.stop && fabsf(sb.u - au) < sb.w / 2 + 8 && fabsf(sb.v - av) < sb.d / 2 + 8) okAxis = false;
                                if (sh != 0 && okAxis) {          // the slanted link must pass clear of the other buildings
                                    for (auto& bl : r.buildings) for (int q = 2; q < 10 && okAxis; ++q) {
                                        float u = o.u + (au - o.u) * q / 10, v = o.v + (av - o.v) * q / 10;
                                        if (&bl != &b && fabsf(u - bl.u) < bl.w / 2 + 1 && fabsf(v - bl.v) < bl.d / 2 + 1) okAxis = false;
                                    }
                                }
                                if (okAxis) {
                                    extra.back().u2 = au; extra.back().v2 = av; ++r.axisLinks; axisPts.push_back({ au, av });
                                    r.pedPts.push_back(o); done = true; ++r.straightLinks; break;
                                }
                              }
                              if (done) break;
                            }
                            {   // a crossing into a stop's bays is refused (in-game: both crossings at the bay end node, x -304.2):
                                // no straight link here, the path search leads the entrance to the footpaths instead
                                float cu = o.u + n.u * (bestT + crossT) / 2, cv = o.v + n.v * (bestT + crossT) / 2;
                                bool byStop = false;
                                for (auto& sb : r.buildings) if (sb.stop && fabsf(sb.u - cu) < sb.w / 2 + 6 && fabsf(sb.v - cv) < sb.d / 2 + 6) byStop = true;
                                if (byStop) {
                                    // a house behind the stop: its footpath goes to the stop's own pedestrian exit (the
                                    // shelters face both sides - user screenshot 2026-11-29: two houses faced the stop
                                    // with no path at all)
                                    float bd = 25; V2 to{};
                                    for (auto& sb : r.buildings) if (sb.stop) for (auto& sc : all[sb.type].conns) if (sc.kind == 0) {
                                        V2 q = PlacedTurn(sb, sc.x, sc.z); q.u += sb.ou; q.v += sb.ov;
                                        float d = hypotf(q.u - o.u, q.v - o.v);
                                        if (d < 5.5f || d >= bd) continue;
                                        bool through = false;
                                        for (auto& bl : r.buildings) for (int k2 = 2; k2 < 9 && !through; ++k2) {
                                            float uu = o.u + (q.u - o.u) * k2 / 10, vv = o.v + (q.v - o.v) * k2 / 10;
                                            if (&bl != &b && fabsf(uu - bl.u) < bl.w / 2 - 1 && fabsf(vv - bl.v) < bl.d / 2 - 1) through = true;
                                        }
                                        if (!through) { bd = d; to = q; }
                                    }
                                    if (bd < 25) { extra.back() = { o.u, o.v, to.u, to.v }; r.pedPts.push_back(o); done = true; ++r.straightLinks; break; }
                                    extra.pop_back(); break;
                                }
                            }
                            if (in.crossLinks && nearJunction) noCross.push_back({ o.u + n.u * bestT, o.v + n.v * bestT, o.u + n.u * crossT, o.v + n.v * crossT });
                            if (in.crossLinks && !nearJunction) { crossAt.push_back(extra.size()); extra.push_back({ o.u + n.u * bestT, o.v + n.v * bestT, o.u + n.u * crossT, o.v + n.v * crossT }); }
                            r.pedPts.push_back(o); done = true; ++r.straightLinks; break;
                        }
                    }
                    if (done) continue;
                    ++r.straightMiss;
                }
                bool has = false; float best = -1; std::vector<V2> line, bestLine;
                std::vector<std::vector<V2>> okLines;    // every entrance that got a route (footpaths, allEntrances)
                int tried = 0;
                const int maxTry = mode == 0 && in.allEntrances ? 8 : 4;
                for (auto& c : t.conns) {
                    if (c.kind != mode) continue;
                    if (mode == 0 && SharedWithRoad(t, c)) continue;   // the driveway takes this exit
                    has = true;
                    if (!gridOk || (mode == 1 && r.roads.empty()) || tried++ >= maxTry) continue;
                    V2 o = PlacedTurn(b, c.x, c.z), n = PlacedTurn(b, c.dx, c.dz);
                    float price = route({ b.ou + o.u, b.ov + o.v }, n, mode, b, line);
                    if (price >= 0 && (best < 0 || price < best)) { best = price; bestLine = line; }
                    if (price >= 0 && mode == 0 && in.allEntrances) okLines.push_back(line);
                }
                if (!has) continue;
                if (best < 0 && mode == 1 && !r.roads.empty()) {
                    // fallback (v0.52, services by the street got no driveway: the search keeps a road 5 m off every
                    // building, so a pub / kiosk / fire station squeezed between neighbours could not even start):
                    // one straight driveway out of the road connection to the street it faces, if it passes 3.5 m
                    // clear of the other buildings and meets the street at least 10 m from a junction.
                    for (auto& c : t.conns) {
                        if (c.kind != 1 || best >= 0) continue;
                        V2 o = PlacedTurn(b, c.x, c.z); o.u += b.ou; o.v += b.ov;
                        V2 n = PlacedTurn(b, c.dx, c.dz); float nl = hypotf(n.u, n.v);
                        if (nl < 0.01f) continue;
                        n.u /= nl; n.v /= nl;
                        float bestT = 1e9f;
                        for (auto& rd : r.roads) {
                            float r2u = rd.u2 - rd.u1, r2v = rd.v2 - rd.v1, den = n.u * r2v - n.v * r2u;
                            if (fabsf(den) < 1e-6f) continue;
                            float tt = ((rd.u1 - o.u) * r2v - (rd.v1 - o.v) * r2u) / den, q = ((rd.u1 - o.u) * n.v - (rd.v1 - o.v) * n.u) / den;
                            if (tt <= 0.5f || tt > 60 || q < 0 || q > 1) continue;
                            float rl = hypotf(r2u, r2v), alongEnd = std::min(q, 1 - q) * rl;
                            bool atJunction = false;           // the street piece may end at a junction: check other streets near the hit
                            float hu = o.u + n.u * tt, hv = o.v + n.v * tt;
                            for (auto& o2 : r.roads) {
                                if (&o2 == &rd) continue;
                                float ddu = o2.u2 - o2.u1, ddv = o2.v2 - o2.v1, l2 = ddu * ddu + ddv * ddv;
                                if (l2 < 1) continue;
                                if (fabsf((ddu * r2u + ddv * r2v) / (sqrtf(l2) * std::max(0.01f, rl))) > 0.95f) continue;   // the same street, next piece
                                float t2 = std::clamp(((hu - o2.u1) * ddu + (hv - o2.v1) * ddv) / l2, 0.0f, 1.0f);
                                if (hypotf(o2.u1 + ddu * t2 - hu, o2.v1 + ddv * t2 - hv) < 10 + o2.width / 2) atJunction = true;
                            }
                            (void)alongEnd;
                            if (!atJunction && tt < bestT) bestT = tt;
                        }
                        if (bestT > 60 || bestT < 10) {   // shorter: the game turns it into a slanted stub into the junction
                            Log("plan: straight driveway for '%s' rot %d: exit %.1f %.1f dir %.2f %.2f, street ahead %.1f m - none usable", t.id.c_str(), b.rot, o.u, o.v, n.u, n.v, bestT);
                            continue;
                        }
                        bool clear = true;
                        for (auto& b2 : r.buildings) {
                            if (&b2 == &b) continue;
                            for (int k = 0; k <= 20 && clear; ++k) {
                                float u = o.u + n.u * bestT * k / 20, v = o.v + n.v * bestT * k / 20;
                                if (fabsf(u - b2.u) < b2.w / 2 + 3.5f && fabsf(v - b2.v) < b2.d / 2 + 3.5f) clear = false;
                            }
                        }
                        if (!clear) { Log("plan: straight driveway for '%s' rot %d: %.1f m ahead blocked by a building", t.id.c_str(), b.rot, bestT); continue; }
                        bestLine = { o, { o.u + n.u * bestT, o.v + n.v * bestT } };
                        best = bestT; ++r.straightDrives;
                        Log("plan: straight driveway for '%s' at u %.0f v %.0f, %.0f m", t.id.c_str(), b.u, b.v, bestT);
                    }
                }
                if (best < 0) { ++(mode ? r.noRoad : r.noPath); if (!mode && b.mirror) r.mirrorNoPath.push_back({ b.u, b.v }); Log("plan: no %s for '%s' at u %.0f v %.0f", mode ? "driveway" : "footpath", t.id.c_str(), b.u, b.v); continue; }
                // the game refuses pieces shorter than ~9 m (road) / ~5 m (footpath): a short leg is folded into its
                // neighbour, so the corner becomes one slanted piece
                auto addLine = [&](std::vector<V2> L) {
                    (mode ? r.roadPts : r.pedPts).push_back(L[0]);
                    const float minL = mode ? 10.0f : 5.5f;
                    for (bool again = true; again && L.size() > 2;) {
                        again = false;
                        for (size_t k = 1; k + 1 < L.size(); ++k) {
                            float l1 = hypotf(L[k].u - L[k - 1].u, L[k].v - L[k - 1].v);
                            float l2 = hypotf(L[k + 1].u - L[k].u, L[k + 1].v - L[k].v);
                            if (l1 < minL || l2 < minL) { L.erase(L.begin() + k); again = true; break; }
                        }
                    }
                    for (size_t k = 0; k + 1 < L.size(); ++k) {
                        PathSeg sg{ L[k].u, L[k].v, L[k + 1].u, L[k + 1].v };
                        if (fabsf(sg.u2 - sg.u1) + fabsf(sg.v2 - sg.v1) < 0.05f) continue;
                        if (mode) r.drives.push_back(sg); else extra.push_back(sg);
                    }
                };
                addLine(bestLine);
                // the other entrances too (user, 2026-11-30: "footpaths to every free entrance, not only the first"):
                // each one 8 m or more from an entrance already linked (two doors side by side share one footpath)
                if (mode == 0 && in.allEntrances) {
                    std::vector<V2> linked{ bestLine[0] };
                    for (auto& L : okLines) {
                        if (L.empty()) continue;
                        bool closeBy = false; for (auto& q : linked) if (hypotf(q.u - L[0].u, q.v - L[0].v) < 8) closeBy = true;
                        if (closeBy) continue;
                        linked.push_back(L[0]); addLine(L); ++r.extraEntrances;
                    }
                }
            }
        }
        if (r.extraEntrances) Log("plan: footpaths to %d further entrances", r.extraEntrances);
        // Paired crossings (user, 2026-11-28: every entrance link crossed its street and ended past the far kerb in
        // nothing - 61 dead ends in the net report). Two crossings of the same street from opposite sides, 5-14 m apart:
        // the first one's far end is joined along the far kerb to the second one's link end, the second crossing is
        // dropped. Both houses reach the street through one crossing, neither leaves a stub.
        {
            std::vector<char> gone(extra.size(), 0);
            int paired = 0;
            struct Cand { float d; size_t a, b; };
            std::vector<Cand> cands;
            const size_t nExtra = extra.size();
            std::vector<size_t> bList = crossAt;    // partners: other crossings, or links near a junction that have none
            for (size_t k = 0; k < noCross.size(); ++k) bList.push_back(nExtra + k);
            auto seg = [&](size_t k) -> const PathSeg& { return k < nExtra ? extra[k] : noCross[k - nExtra]; };
            if (in.pairCrossings) for (size_t i : crossAt) for (size_t j : bList) if (i != j) {
                const PathSeg &A = extra[i], &B = seg(j);
                float au = A.u2 - A.u1, av = A.v2 - A.v1, al = hypotf(au, av);
                if (al < 1) continue;
                au /= al; av /= al;
                float bu = B.u2 - B.u1, bv = B.v2 - B.v1, bl = std::max(0.01f, hypotf(bu, bv));
                if ((au * bu + av * bv) / bl > -0.95f) continue;                         // opposite directions only
                // B's start (its link end) must lie on A's far side, on the line through A's far end along the street
                float ru = B.u1 - A.u2, rv = B.v1 - A.v2;
                float across = ru * au + rv * av, along = fabsf(ru * -av + rv * au);
                // two houses straight opposite (<= 2 m): one crossing from link end to link end (in-game: both crossings on
                // the same spot, the second refused); 5-14 m: a piece along the far kerb
                if (fabsf(across) > 1.0f || (along > 2.0f && along < 5.0f) || along > 14.0f) continue;
                cands.push_back({ along, i, j });
            }
            std::sort(cands.begin(), cands.end(), [](const Cand& x, const Cand& y) { return x.d < y.d; });
            std::vector<char> used(nExtra + noCross.size(), 0);
            int corner = 0, opposite = 0, sideJoin = 0;
            for (auto& c : cands) {
                if (used[c.a] || used[c.b]) continue;
                const PathSeg A = extra[c.a], B = seg(c.b);
                bool blocked = false;            // the joining piece must not run through a building
                for (auto& bl : r.buildings) for (int q = 1; q < 10 && !blocked; ++q) {
                    float u = A.u2 + (B.u1 - A.u2) * q / 10, v = A.v2 + (B.v1 - A.v2) * q / 10;
                    if (fabsf(u - bl.u) < bl.w / 2 && fabsf(v - bl.v) < bl.d / 2) blocked = true;
                }
                if (blocked) continue;
                used[c.a] = used[c.b] = 1; ++paired;
                if (c.b < nExtra) gone[c.b] = 1; else ++corner;
                if (c.d <= 2.0f) { extra[c.a].u2 = B.u1; extra[c.a].v2 = B.v1; ++opposite; continue; }
                extra.push_back({ A.u2, A.v2, B.u1, B.v1 }); r.kerbLinks.push_back(extra.back());
            }
            // a link near a junction that found no partner across: joined along its own kerb to the nearest crossing of
            // a neighbour on the same side (5-14 m)
            for (size_t k = 0; k < noCross.size(); ++k) {
                if (used[nExtra + k]) continue;
                const PathSeg N = noCross[k];
                float nu = N.u2 - N.u1, nv = N.v2 - N.v1, nl = hypotf(nu, nv);
                if (nl < 1) continue;
                nu /= nl; nv /= nl;
                float bestD = 1e9f; V2 to{};
                for (size_t i : crossAt) {
                    if (gone[i]) continue;
                    const PathSeg& A = extra[i];
                    float au = A.u2 - A.u1, av = A.v2 - A.v1, al = std::max(0.01f, hypotf(au, av));
                    if ((au * nu + av * nv) / al < 0.95f) continue;                      // same direction: same side
                    float ru = A.u1 - N.u1, rv = A.v1 - N.v1;
                    float across = ru * nu + rv * nv, along = fabsf(ru * -nv + rv * nu);
                    if (fabsf(across) > 1.0f || along < 5.0f || along > 14.0f || along >= bestD) continue;
                    bool blocked = false;
                    for (auto& bl : r.buildings) for (int q = 1; q < 10 && !blocked; ++q) {
                        float u = N.u1 + (A.u1 - N.u1) * q / 10, v = N.v1 + (A.v1 - N.v1) * q / 10;
                        if (fabsf(u - bl.u) < bl.w / 2 && fabsf(v - bl.v) < bl.d / 2) blocked = true;
                    }
                    if (!blocked) { bestD = along; to = { A.u1, A.v1 }; }
                }
                if (bestD < 1e8f) { extra.push_back({ N.u1, N.v1, to.u, to.v }); r.kerbLinks.push_back(extra.back()); ++sideJoin; used[nExtra + k] = 1; }
            }
            std::vector<PathSeg> keep;
            for (size_t k = 0; k < extra.size(); ++k) if (k >= gone.size() || !gone[k]) keep.push_back(extra[k]);
            extra.swap(keep);
            if (!crossAt.empty()) Log("plan: crossings %d, %d pairs share one crossing (%d straight opposite, %d for a link too near a junction), %d links near a junction joined to a neighbour's crossing, %d left without",
                (int)crossAt.size(), paired, opposite, corner, sideJoin, (int)noCross.size() - corner - sideJoin);
        }
        r.paths.insert(r.paths.end(), extra.begin(), extra.end());

        // Connectivity of the plan: every building must reach the street (or, without a street, the main footpath
        // net). Lines touch when an end of one lies on the other. A house whose entrance is in a piece cut off from
        // the rest is dropped together with its link - no lone houses far away.
        {
            std::vector<PathSeg> segs = r.paths;
            const size_t nP = segs.size();
            for (auto& rd : r.roads) segs.push_back({ rd.u1, rd.v1, rd.u2, rd.v2 });
            for (auto& dv : r.drives) segs.push_back(dv);
            // a stop is a pass-through piece of the street: the street and its pavement lines are cut where it stands,
            // people walk through it
            for (auto& b : r.buildings) if (b.stop) {
                float h = roadHalf + 2;
                segs.push_back({ b.ou - b.w / 2 - 1, roadV - h, b.ou + b.w / 2 + 1, roadV - h });
                segs.push_back({ b.ou - b.w / 2 - 1, roadV + h, b.ou + b.w / 2 + 1, roadV + h });
                segs.push_back({ b.ou - b.w / 2 - 1, roadV, b.ou + b.w / 2 + 1, roadV });
                segs.push_back({ b.u - b.w / 2 - 1, b.v - b.d / 2 - 1, b.u + b.w / 2 + 1, b.v - b.d / 2 - 1 });   // its edges, where footpaths end
                segs.push_back({ b.u - b.w / 2 - 1, b.v + b.d / 2 + 1, b.u + b.w / 2 + 1, b.v + b.d / 2 + 1 });
            }
            std::vector<int> par(segs.size());
            for (size_t k = 0; k < par.size(); ++k) par[k] = (int)k;
            std::function<int(int)> root = [&](int x) { return par[x] == x ? x : par[x] = root(par[x]); };
            auto onSeg = [](const PathSeg& sg, float u, float v, float tol) {
                float du = sg.u2 - sg.u1, dv = sg.v2 - sg.v1, l2 = du * du + dv * dv;
                float t = l2 > 1e-6f ? std::clamp(((u - sg.u1) * du + (v - sg.v1) * dv) / l2, 0.0f, 1.0f) : 0.0f;
                return hypotf(sg.u1 + du * t - u, sg.v1 + dv * t - v) < tol;
            };
            for (size_t a = 0; a < segs.size(); ++a)
                for (size_t b = a + 1; b < segs.size(); ++b) {
                    const float tol = (a >= nP || b >= nP) ? 7.0f : 1.0f;    // a street is wide: a pavement line touches it
                    if (onSeg(segs[b], segs[a].u1, segs[a].v1, tol) || onSeg(segs[b], segs[a].u2, segs[a].v2, tol) ||
                        onSeg(segs[a], segs[b].u1, segs[b].v1, tol) || onSeg(segs[a], segs[b].u2, segs[b].v2, tol)) par[root((int)a)] = root((int)b);
                }
            // the main net: the one holding the streets, or the biggest one
            std::vector<int> cnt(segs.size(), 0);
            for (size_t k = 0; k < segs.size(); ++k) ++cnt[root((int)k)];
            int mainRoot = -1;
            if (segs.size() > nP) mainRoot = root((int)nP);
            else for (size_t k = 0; k < segs.size(); ++k) if (mainRoot < 0 || cnt[root((int)k)] > cnt[mainRoot]) mainRoot = root((int)k);
            // A piece of footpath net cut off from the rest (a block squeezed by a crooked outline whose gates found no
            // street) is joined by the shortest straight link that stays inside the outline and off the buildings,
            // instead of dropping its houses.
            std::vector<PathSeg> joins;
            // only pieces with an entrance on them are worth joining; per sample point the nearest main footpath, the
            // candidates checked against buildings from the shortest up (a full check per pair took minutes)
            std::vector<char> hasDoor(segs.size(), 0);
            if (mainRoot >= 0) for (auto& b : r.buildings) for (auto& c : all[b.type].conns) {
                if (c.kind != 0) continue;
                V2 o = PlacedTurn(b, c.x, c.z); o.u += b.ou; o.v += b.ov;
                for (size_t k = 0; k < nP; ++k) if (onSeg(segs[k], o.u, o.v, 2.5f)) hasDoor[root((int)k)] = 1;
            }
            if (mainRoot >= 0) for (int round = 0; round < 40; ++round) {
                struct Cand { float d; V2 p, q; int ra; };
                std::vector<Cand> cand;
                const int mr = root(mainRoot);
                for (size_t a = 0; a < nP; ++a) {
                    int ra = root((int)a);
                    if (ra == mr || !hasDoor[ra]) continue;
                    for (int e = 0; e < 3; ++e) {
                        float t = e * 0.5f;
                        V2 p{ segs[a].u1 + (segs[a].u2 - segs[a].u1) * t, segs[a].v1 + (segs[a].v2 - segs[a].v1) * t };
                        float bd = 70.0f; V2 bq{};
                        for (size_t b = 0; b < nP; ++b) {
                            if (root((int)b) != mr) continue;     // to a real footpath of the main net
                            const PathSeg& sg = segs[b];
                            float du = sg.u2 - sg.u1, dv = sg.v2 - sg.v1, l2 = du * du + dv * dv;
                            float tt = l2 > 1e-6f ? std::clamp(((p.u - sg.u1) * du + (p.v - sg.v1) * dv) / l2, 0.0f, 1.0f) : 0.0f;
                            V2 q{ sg.u1 + du * tt, sg.v1 + dv * tt };
                            float d = hypotf(q.u - p.u, q.v - p.v);
                            if (d < bd && d >= 2.0f) { bd = d; bq = q; }
                        }
                        if (bd < 70.0f) cand.push_back({ bd, p, bq, ra });
                    }
                }
                std::sort(cand.begin(), cand.end(), [](const Cand& x, const Cand& y) { return x.d < y.d; });
                int fromRoot = -1; V2 fa{}, fb{};
                for (size_t k = 0; k < cand.size() && k < 60 && fromRoot < 0; ++k) {
                    const Cand& c = cand[k]; bool ok = true;
                    for (int s = 1; s < 20 && ok; ++s) {
                        float u = c.p.u + (c.q.u - c.p.u) * s / 20, v = c.p.v + (c.q.v - c.p.v) * s / 20;
                        if (!PolyContains(in.poly, u, v)) ok = false;
                        for (auto& bl : r.buildings) if (fabsf(u - bl.u) < bl.w / 2 + 2.5f && fabsf(v - bl.v) < bl.d / 2 + 2.5f) { ok = false; break; }
                    }
                    if (ok) { fromRoot = c.ra; fa = c.p; fb = c.q; }
                }
                if (fromRoot < 0) break;
                joins.push_back({ fa.u, fa.v, fb.u, fb.v });
                par[root(fromRoot)] = mr;
            }
            if (!joins.empty()) { mainRoot = root(mainRoot); Log("plan: %d cut-off footpath pieces joined to the net", (int)joins.size()); }
            if (mainRoot >= 0) {
                std::vector<Placed> keep;
                for (auto& b : r.buildings) {
                    const BuildingType& t = all[b.type];
                    bool hasPed = false, ok = false;
                    for (auto& c : t.conns) {
                        if (c.kind != 0) continue;
                        hasPed = true;
                        V2 o = PlacedTurn(b, c.x, c.z); o.u += b.ou; o.v += b.ov;
                        for (size_t k = 0; k < segs.size() && !ok; ++k) if (root((int)k) == mainRoot && onSeg(segs[k], o.u, o.v, 2.5f)) ok = true;
                    }
                    if (!hasPed || ok || b.stop || b.net >= 0) { keep.push_back(b); continue; }
                    ++r.cutOff;
                    Log("plan: dropped '%s' at u %.1f v %.1f (entrance not on the street net)", t.id.c_str(), b.u, b.v);
                }
                r.buildings.swap(keep);
                std::vector<PathSeg> np;
                for (size_t k = 0; k < nP; ++k) { if (root((int)k) == mainRoot) np.push_back(r.paths[k]); else ++r.cutOffPaths; }
                for (auto& j : joins) np.push_back(j);
                r.paths.swap(np);
            }
        }

        // Utility lines by the game's rules: a pipe joins two buildings only, so every node hangs on a switch and the
        // switches form a chain (the last node is fed by the previous switch); a medium-voltage wire runs from a
        // transformer output straight to a substation. The head of each chain is left for the player to feed.
        if (gridOk) {
            // a line from inside the zone (a) toward a point outside (b) stops where it leaves the outline, 3 m inside
            auto toEdge = [&](V2 a, V2 b) {
                if (PolyContains(in.poly, b.u, b.v)) return b;
                float len = hypotf(b.u - a.u, b.v - a.v), last = 0;
                for (float s = 0; s <= len; s += 1.0f) {
                    if (!PolyContains(in.poly, a.u + (b.u - a.u) * s / len, a.v + (b.v - a.v) * s / len)) break;
                    last = s;
                }
                last = std::max(0.0f, last - 3);
                return V2{ a.u + (b.u - a.u) * last / std::max(1.0f, len), a.v + (b.v - a.v) * last / std::max(1.0f, len) };
            };
            auto feed = [&](int net, V2 ext, float extH, V2 at, float atH, float& lenOut) {
                // a source outside the zone: no line at all (a wire or pipe ending in the air is refused by the game,
                // v0.42.0 test) - the node's input is left for the player to feed from wherever he likes
                if (!PolyContains(in.poly, ext.u, ext.v)) { V2 e0 = toEdge(at, ext); lenOut = hypotf(e0.u - at.u, e0.v - at.v); return; }
                V2 e = toEdge(at, ext);
                float len = hypotf(e.u - at.u, e.v - at.v);
                if (len < 6) { lenOut = 0; return; }        // the port is at the edge already
                r.utilLines.push_back({ net, e.u, e.v, at.u, at.v, PolyContains(in.poly, ext.u, ext.v) ? extH : 0.0f, atH });
                lenOut = len;
            };
            auto port = [&](const Placed& b, int kind, int nth) -> const Conn* {
                for (auto& c : all[b.type].conns) if (c.kind == kind && nth-- == 0) return &c;
                return nullptr;
            };
            auto pipe = [&](int net, const Placed* A, const Conn* ca, const Placed* B, const Conn* cb) {
                if (!A || !B || !ca || !cb) { ++r.utilNoLine[net]; return; }
                if (net == 3) {     // a wire goes over everything on poles: always one straight piece, port to port
                    // The game snaps a wire end only to a port that faces the wire (log v0.53: the plan's first input of a
                    // substation, facing away, never snapped, the game took the input on the side the wire came from and
                    // refused the rest). So each end takes the free port of the same kind facing the other building best.
                    static std::vector<std::pair<const Placed*, const Conn*>> used;
                    { bool any = false; for (auto& l : r.utilLines) if (l.net == 3) any = true; if (!any) used.clear(); }   // a new plan
                    auto pick = [&](const Placed* X, const Conn* cx, const Placed* Y) {
                        const Conn* best = cx; float bd = -2;
                        for (auto& c : all[X->type].conns) {
                            if (c.kind != cx->kind) continue;
                            bool taken = false; for (auto& u : used) if (u.first == X && u.second == &c) taken = true;
                            if (taken) continue;
                            V2 o = PlacedTurn(*X, c.x, c.z), n = PlacedTurn(*X, c.dx, c.dz);
                            float tu = Y->ou - (X->ou + o.u), tv = Y->ov - (X->ov + o.v), tl = hypotf(tu, tv), nl = hypotf(n.u, n.v);
                            if (tl < 0.01f || nl < 0.01f) continue;
                            float d = (n.u * tu + n.v * tv) / (nl * tl);
                            if (d > bd) { bd = d; best = &c; }
                        }
                        used.push_back({ X, best });
                        return best;
                    };
                    ca = pick(A, ca, B); cb = pick(B, cb, A);
                    // and it does NOT go over everything: the game puts a pole at every piece end and refuses one on a
                    // building (in-game log: the pole 7 m from a house was refused, the line broke there). So a wire takes
                    // the straight way only when it is clear of buildings, else the pipe route round them (below).
                }
                V2 p = PlacedTurn(*A, ca->x, ca->z), pn = PlacedTurn(*A, ca->dx, ca->dz);
                V2 q = PlacedTurn(*B, cb->x, cb->z), qn = PlacedTurn(*B, cb->dx, cb->dz);
                p.u += A->ou; p.v += A->ov; q.u += B->ou; q.v += B->ov;
                // the search ends at the first free spot straight out of the target's connection
                int qd = fabsf(qn.u) >= fabsf(qn.v) ? (qn.u > 0 ? 0 : 2) : (qn.v > 0 ? 1 : 3);
                V2 qo = q;
                for (int s = 0; s < 60 && fabsf(qo.u - B->u) < B->w / 2 + 1 + cell && fabsf(qo.v - B->v) < B->d / 2 + 1 + cell; ++s) { qo.u += du[qd]; qo.v += dv[qd]; }
                // nothing in the way: one straight piece from port to port, the way a player draws it (pieces joined end
                // to end come out as arcs in the game, so corners are the fallback only)
                {
                    float len = hypotf(q.u - p.u, q.v - p.v); bool clear = len > 0.5f;
                    for (float s = 3; clear && s < len - 3; s += 1.0f) {
                        float cu = p.u + (q.u - p.u) * s / len, cv = p.v + (q.v - p.v) * s / len;
                        if (block[(size_t)cj(cv) * W + ci(cu)] & 4) clear = false;
                    }
                    if (clear) { r.utilLines.push_back({ net, p.u, p.v, q.u, q.v, ca->y, cb->y }); r.utilLen[net] += len; return; }
                    // a wire is one line port to port in any case: the build searches its poles in the game (probe
                    // search, engine.cpp). The grid route round the houses found no way for 3 of 4 substations and
                    // they got no wire at all (power report 2026-11-29: 1 of 4 fed)
                    if (net == 3 && len > 0.5f) { r.utilLines.push_back({ net, p.u, p.v, q.u, q.v, ca->y, cb->y }); r.utilLen[net] += len; return; }
                }
                size_t gc = (size_t)cj(qo.v) * W + ci(qo.u);
                goal[gc] |= 4;
                std::vector<V2> line;
                float price = route(p, pn, 2, *A, line);
                goal[gc] &= ~4;
                if (price < 0) { ++r.utilNoLine[net]; return; }
                line.push_back(q);
                if (net >= 3)       // wire: a span shorter than 20 m between poles is refused (in-game log) - fold it into its neighbour
                    for (bool again = true; again && line.size() > 2;) {
                        again = false;
                        for (size_t k = 1; k + 1 < line.size(); ++k) {
                            float l1 = hypotf(line[k].u - line[k - 1].u, line[k].v - line[k - 1].v), l2 = hypotf(line[k + 1].u - line[k].u, line[k + 1].v - line[k].v);
                            float dq = hypotf(line[k].u - q.u, line[k].v - q.v), dp = hypotf(line[k].u - p.u, line[k].v - p.v);   // a pole within the snap reach of an end building jumps onto its port
                            if (l1 < 20 || l2 < 20 || dq < 15 || dp < 15) { line.erase(line.begin() + k); again = true; break; }
                        }
                    }
                if (net >= 3 && line.size() > 2) {   // a routed wire arrives from its last span: the port must face that span
                    auto face = [&](const Placed* X, const Conn* cur, V2 from) {
                        const Conn* best = cur; float bd = -2;
                        for (auto& c : all[X->type].conns) {
                            if (c.kind != cur->kind) continue;
                            V2 o = PlacedTurn(*X, c.x, c.z), nn = PlacedTurn(*X, c.dx, c.dz);
                            float tu = from.u - (X->ou + o.u), tv = from.v - (X->ov + o.v), tl = hypotf(tu, tv), nl = hypotf(nn.u, nn.v);
                            if (tl < 0.01f || nl < 0.01f) continue;
                            float d = (nn.u * tu + nn.v * tv) / (nl * tl);
                            if (d > bd) { bd = d; best = &c; }
                        }
                        return best;
                    };
                    cb = face(B, cb, line[line.size() - 2]);   // the target port faces the last span; the start port is never re-picked (that gave several lines one port)
                    V2 o = PlacedTurn(*B, cb->x, cb->z); line.back() = { B->ou + o.u, B->ov + o.v };
                }
                for (size_t k = 0; k + 1 < line.size(); ++k) {
                    float len = hypotf(line[k + 1].u - line[k].u, line[k + 1].v - line[k].v);
                    if (len < 0.05f) continue;
                    r.utilLines.push_back({ net, line[k].u, line[k].v, line[k + 1].u, line[k + 1].v, k == 0 ? ca->y : 0.0f, k + 2 == line.size() ? cb->y : 0.0f });
                    r.utilLen[net] += len;
                }
            };
            for (int k = 0; k < 4; ++k) {
                std::vector<const Placed*> nodes, helps;
                for (auto& b : r.buildings) if (b.net == k) (b.role ? helps : nodes).push_back(&b);
                if (k == 3) {
                    if (!in.extPorts.empty()) {
                        auto nearest = [&](int want, V2 at, float& d) -> const PlanInput::ExtPort* {
                            const PlanInput::ExtPort* b = nullptr; d = 3000;
                            for (auto& e : in.extPorts) if (e.kind == want && hypotf(e.u - at.u, e.v - at.v) < d) { d = hypotf(e.u - at.u, e.v - at.v); b = &e; }
                            return b;
                        };
                        if (!helps.empty()) {
                            for (auto* h : helps) if (const Conn* hc = port(*h, 10, 0)) {
                                V2 hp = PlacedTurn(*h, hc->x, hc->z); hp.u += h->ou; hp.v += h->ov; float d;
                                if (auto* e = nearest(11, hp, d)) { float l; feed(4, { e->u, e->v }, e->h, hp, hc->y, l); r.utilFeed[3] = std::max(r.utilFeed[3], l); }
                            }
                        } else for (auto* n : nodes) if (const Conn* nc = port(*n, 8, 0)) {
                            V2 np = PlacedTurn(*n, nc->x, nc->z); np.u += n->ou; np.v += n->ov; float d;
                            if (auto* e = nearest(9, np, d)) { float l; feed(3, { e->u, e->v }, e->h, np, nc->y, l); r.utilFeed[3] = std::max(r.utilFeed[3], l); }
                        }
                    }
                    std::vector<int> used(helps.size(), 0);
                    for (auto* n : nodes) {
                        int best = -1; float bd = 1e9f;
                        for (size_t h = 0; h < helps.size(); ++h) {
                            float d = hypotf(helps[h]->u - n->u, helps[h]->v - n->v);
                            if (port(*helps[h], 9, used[h]) && d < bd) { bd = d; best = (int)h; }
                        }
                        if (best < 0) { ++r.utilNoLine[k]; continue; }
                        pipe(k, helps[best], port(*helps[best], 9, used[best]), n, port(*n, 8, 0));
                        ++used[best];
                    }
                    continue;
                }
                const int nodeKind = k == 0 ? 2 : k == 1 ? 5 : 6, downKind = k == 0 ? 3 : k == 1 ? 4 : 6, upKind = nodeKind;
                const int upNth = k == 2 ? 2 : 0;
                // feed from what already stands: the head of the chain (the first switch's upstream port, or the first
                // node's port when there are no switches) gets one straight line from the nearest existing building
                // that has the matching port - water output, sewage input, heating
                if (!nodes.empty() && !in.extPorts.empty()) {
                    const Placed* head = nodes[0]; int hk = nodeKind, hn = 0;
                    for (auto* h : helps) if (h->grp == nodes[0]->grp) { head = h; hk = upKind; hn = upNth; }
                    if (const Conn* hc = port(*head, hk, hn)) {
                        V2 hp = PlacedTurn(*head, hc->x, hc->z); hp.u += head->ou; hp.v += head->ov;
                        const int want = k == 0 ? 3 : k == 1 ? 4 : 6;
                        const PlanInput::ExtPort* best = nullptr; float bd = 1500;
                        PlanInput::ExtPort own{};
                        if (k == 2) for (auto& b : r.buildings) if (all[b.type].id == "heating_plant_small")      // the plan's own boiler house
                            for (auto& c : all[b.type].conns) if (c.kind == 6 || c.kind == 7) {
                                V2 o = PlacedTurn(b, c.x, c.z); own = { c.kind, b.ou + o.u, b.ov + o.v, c.y }; best = &own; bd = hypotf(own.u - hp.u, own.v - hp.v); break;
                            }
                        if (!best) for (auto& e : in.extPorts) if ((e.kind == want || (k == 2 && e.kind == 7)) && hypotf(e.u - hp.u, e.v - hp.v) < bd) { bd = hypotf(e.u - hp.u, e.v - hp.v); best = &e; }
                        if (best) { float l; feed(k, { best->u, best->v }, best->h, hp, hc->y, l); r.utilLen[k] += l; r.utilFeed[k] = l; }
                    }
                }
                const Placed* prev = nullptr; int prevPort = 0;
                for (auto* n : nodes) {
                    const Placed* H = nullptr;
                    for (auto* h : helps) if (h->grp == n->grp) H = h;
                    if (H) {
                        if (prev) pipe(k, prev, port(*prev, downKind, prevPort++), H, port(*H, upKind, upNth));
                        pipe(k, H, port(*H, downKind, 0), n, port(*n, nodeKind, 0));
                        prev = H; prevPort = 1;
                    } else if (prev) pipe(k, prev, port(*prev, downKind, prevPort++), n, port(*n, nodeKind, 0));
                }
            }
        }
    }
    // Junctions at least 6 m apart. The builder cuts every footpath where another one ends on it, and the game refuses
    // pieces shorter than ~5 m: two entrance links meeting the ring 3 m apart, or one 2 m from a corner, left a short
    // piece the game threw away - and the ring broke there. A line end that lands within 6 m of another junction (or
    // of the host line's end) is moved onto it.
    for (int pass = 0; pass < 3; ++pass)
        for (size_t h = 0; h < r.paths.size(); ++h) {
            PathSeg& H = r.paths[h];
            float du = H.u2 - H.u1, dv = H.v2 - H.v1, L = hypotf(du, dv);
            if (L < 1) continue;
            struct J { float t; size_t k; int e; };
            std::vector<J> js;
            for (size_t k = 0; k < r.paths.size(); ++k) {
                if (k == h) continue;
                for (int e = 0; e < 2; ++e) {
                    float pu = e ? r.paths[k].u2 : r.paths[k].u1, pv = e ? r.paths[k].v2 : r.paths[k].v1;
                    float t = ((pu - H.u1) * du + (pv - H.v1) * dv) / (L * L);
                    if (t < -0.01f || t > 1.01f) continue;
                    if (hypotf(H.u1 + du * t - pu, H.v1 + dv * t - pv) > 0.6f) continue;
                    js.push_back({ std::clamp(t, 0.0f, 1.0f) * L, k, e });
                }
            }
            if (js.empty()) continue;
            std::sort(js.begin(), js.end(), [](const J& a, const J& b) { return a.t < b.t; });
            std::vector<float> fixedAt{ 0.0f, L };           // the host's own ends
            for (auto& j : js) {
                float best = -1, bd = 6.0f;
                for (float x : fixedAt) if (fabsf(x - j.t) < bd && fabsf(x - j.t) > 0.05f) { bd = fabsf(x - j.t); best = x; }
                if (best < 0) { bool same = false; for (float x : fixedAt) if (fabsf(x - j.t) <= 0.05f) same = true; if (!same) fixedAt.push_back(j.t); continue; }
                float& eu = j.e ? r.paths[j.k].u2 : r.paths[j.k].u1; float& ev = j.e ? r.paths[j.k].v2 : r.paths[j.k].v1;
                eu = H.u1 + du * best / L; ev = H.v1 + dv * best / L;
            }
        }
    // a footpath running along a street at the pavement distance is only the walking line: people walk on the edges
    // of the street itself, nothing is built there
    r.pathBuild.assign(r.paths.size(), 1);
    for (size_t k = 0; k < r.paths.size(); ++k) {
        const PathSeg& p = r.paths[k];
        bool kerb = false;      // a paired crossing's piece along the far kerb: built, after its crossing (value 2)
        for (auto& q : r.kerbLinks) if (fabsf(q.u1 - p.u1) + fabsf(q.v1 - p.v1) + fabsf(q.u2 - p.u2) + fabsf(q.v2 - p.v2) < 0.1f) kerb = true;
        if (kerb) { r.pathBuild[k] = 2; continue; }
        for (auto& rd : r.roads) {
            bool horiz = fabsf(rd.v1 - rd.v2) < 0.01f, phoriz = fabsf(p.v1 - p.v2) < 0.01f;
            bool vert = fabsf(rd.u1 - rd.u2) < 0.01f, pvert = fabsf(p.u1 - p.u2) < 0.01f;
            if (!((horiz && phoriz) || (vert && pvert))) continue;
            float off = horiz ? fabsf(p.v1 - rd.v1) : fabsf(p.u1 - rd.u1);
            if (off > rd.width / 2 + 0.5f && off < rd.width / 2 + 3.5f) { r.pathBuild[k] = 0; break; }
        }
    }
    // A footpath that reaches a street must be drawn onto the street itself: the pavement line is not built, so a
    // path stopping there hangs in the air next to the road and the game does not join them. Each end lying on a
    // pavement line is carried across the pavement to the street's axis (the game makes the joint / crossing).
    // (not in the village layout: there the links end at the pavement edge - a piece carried onto the road axis was refused, v0.42.0 test)
    for (size_t k = 0; k < r.paths.size() && in.layout != 2; ++k) {
        if (!r.pathBuild[k]) continue;
        PathSeg& p = r.paths[k];
        for (int e = 0; e < 2; ++e) {
            float& eu = e ? p.u2 : p.u1; float& ev = e ? p.v2 : p.v1;
            for (size_t j = 0; j < r.paths.size(); ++j) {
                if (r.pathBuild[j]) continue;
                const PathSeg& q = r.paths[j];
                bool horiz = fabsf(q.v1 - q.v2) < 0.01f;
                if (horiz ? (fabsf(ev - q.v1) > 0.6f || eu < std::min(q.u1, q.u2) - 1 || eu > std::max(q.u1, q.u2) + 1)
                          : (fabsf(eu - q.u1) > 0.6f || ev < std::min(q.v1, q.v2) - 1 || ev > std::max(q.v1, q.v2) + 1)) continue;
                for (auto& rd : r.roads) {
                    bool rh = fabsf(rd.v1 - rd.v2) < 0.01f;
                    if (rh != horiz) continue;
                    float off = horiz ? fabsf(q.v1 - rd.v1) : fabsf(q.u1 - rd.u1);
                    if (off < rd.width / 2 + 0.5f || off > rd.width / 2 + 3.5f) continue;
                    if (horiz) ev = rd.v1; else eu = rd.u1;
                    break;
                }
                break;
            }
        }
    }
    // Footpath / street / building conflicts (user report v0.49: paths cut diagonally over streets near junctions,
    // ran under buildings and along the carriageway, short stubs hung in the air; the game then refused those pieces
    // and also neighbouring roads and lines). A built footpath is dropped when it
    //  - runs along a street inside its carriageway,
    //  - crosses a street at a slant (> ~10 degrees off square) or within 8 m of a street junction / corner,
    //  - passes through a building (footprint shrunk 1.5 m: entrance links end on the wall),
    //  - is a short (< 20 m) stub whose end touches nothing (no footpath, street or building).
    {
        auto segDist = [](float pu, float pv, float au, float av, float bu, float bv) {
            float du = bu - au, dv = bv - av, l2 = du * du + dv * dv;
            float t = l2 > 0 ? std::clamp(((pu - au) * du + (pv - av) * dv) / l2, 0.0f, 1.0f) : 0.0f;
            return hypotf(au + du * t - pu, av + dv * t - pv);
        };
        auto cross = [](float au, float av, float bu, float bv, float cu, float cv, float du, float dv, float& t) {
            float ru = bu - au, rv = bv - av, su = du - cu, sv = dv - cv, den = ru * sv - rv * su;
            if (fabsf(den) < 1e-6f) return false;
            t = ((cu - au) * sv - (cv - av) * su) / den; float w = ((cu - au) * rv - (cv - av) * ru) / den;
            return t > 0.02f && t < 0.98f && w > -0.02f && w < 1.02f;
        };
        // street junctions and corners: piece ends shared by 3+ ends, or by 2 that turn
        std::vector<V2> junc;
        for (size_t i = 0; i < r.roads.size(); ++i) for (int e = 0; e < 2; ++e) {
            const RoadSeg& a = r.roads[i]; float pu = e ? a.u2 : a.u1, pv = e ? a.v2 : a.v1;
            int n = 0; bool turn = false; float adu = a.u2 - a.u1, adv = a.v2 - a.v1, al = std::max(0.01f, hypotf(adu, adv));
            for (auto& b : r.roads) for (int f = 0; f < 2; ++f) {
                float qu = f ? b.u2 : b.u1, qv = f ? b.v2 : b.v1;
                if (hypotf(qu - pu, qv - pv) > 1.0f) continue;
                ++n; float bl = std::max(0.01f, hypotf(b.u2 - b.u1, b.v2 - b.v1));
                if (fabsf((adu * (b.u2 - b.u1) + adv * (b.v2 - b.v1)) / (al * bl)) < 0.95f) turn = true;
            }
            if (n >= 3 || (n == 2 && turn)) junc.push_back({ pu, pv });
        }
        int onRoad = 0, slant = 0, nearJ = 0, inBld = 0, stub = 0;
        for (size_t k = 0; k < r.paths.size(); ++k) {
            if (!r.pathBuild[k]) continue;
            const PathSeg& p = r.paths[k];
            float pdu = p.u2 - p.u1, pdv = p.v2 - p.v1, pl = hypotf(pdu, pdv);
            if (pl < 0.5f) { r.pathBuild[k] = 0; continue; }
            bool drop = false;
            for (auto& rd : r.roads) {
                if (rd.curve) continue;
                float rdu = rd.u2 - rd.u1, rdv = rd.v2 - rd.v1, rl = std::max(0.01f, hypotf(rdu, rdv));
                float c = fabsf((pdu * rdu + pdv * rdv) / (pl * rl));
                if (c > 0.98f && segDist(p.u1, p.v1, rd.u1, rd.v1, rd.u2, rd.v2) < rd.width / 2 + 0.3f
                              && segDist(p.u2, p.v2, rd.u1, rd.v1, rd.u2, rd.v2) < rd.width / 2 + 0.3f) { drop = true; ++onRoad; break; }
                float t;
                if (cross(p.u1, p.v1, p.u2, p.v2, rd.u1, rd.v1, rd.u2, rd.v2, t)) {
                    if (c > 0.17f) { drop = true; ++slant; break; }
                    float xu = p.u1 + pdu * t, xv = p.v1 + pdv * t;
                    for (auto& j : junc) if (hypotf(j.u - xu, j.v - xv) < 8.0f) { drop = true; break; }
                    if (drop) { ++nearJ; break; }
                }
            }
            // an end on a street next to its junction: the game does not join a footpath into a road junction (user)
            for (int e = 0; e < 2 && !drop; ++e) {
                float eu = e ? p.u2 : p.u1, ev = e ? p.v2 : p.v1;
                bool onStreet = false, onAxis = false;
                for (auto& rd : r.roads) { float d = segDist(eu, ev, rd.u1, rd.v1, rd.u2, rd.v2); if (d < rd.width / 2 + 3.0f) onStreet = true; if (d < 0.6f) onAxis = true; }
                if (!onStreet) continue;
                // an entrance link ending on the axis was placed >= 10.5 m from every node already (v0.97); the 16 m
                // rule dropped 9 of them, the game took such a link in a probe
                const float lim = onAxis ? 13.9f : 12.0f + 4.0f;
                for (auto& j : junc) if (hypotf(j.u - eu, j.v - ev) < lim) { drop = true; ++nearJ; break; }
            }
            for (size_t b = 0; b < r.buildings.size() && !drop; ++b) {
                const Placed& B = r.buildings[b];
                float hu = B.w / 2 - 1.5f, hv = B.d / 2 - 1.5f;
                if (hu <= 0 || hv <= 0) continue;
                for (int s2 = 0; s2 <= 20; ++s2) {
                    float u = p.u1 + pdu * s2 / 20, v = p.v1 + pdv * s2 / 20;
                    if (fabsf(u - B.u) < hu && fabsf(v - B.v) < hv) { drop = true; ++inBld; break; }
                }
            }
            if (drop) r.pathBuild[k] = 0;
        }
        for (int pass = 0; pass < 5; ++pass) {
            bool changed = false;
            for (size_t k = 0; k < r.paths.size(); ++k) {
                if (!r.pathBuild[k]) continue;
                const PathSeg& p = r.paths[k];
                if (hypotf(p.u2 - p.u1, p.v2 - p.v1) >= 20) continue;
                for (int e = 0; e < 2; ++e) {
                    float eu = e ? p.u2 : p.u1, ev = e ? p.v2 : p.v1;
                    bool touch = false;
                    for (size_t j = 0; j < r.paths.size() && !touch; ++j)
                        if (j != k && r.pathBuild[j] && segDist(eu, ev, r.paths[j].u1, r.paths[j].v1, r.paths[j].u2, r.paths[j].v2) < 1.0f) touch = true;
                    for (size_t j = 0; j < r.paths.size() && !touch; ++j)       // a walking line along a street counts as the street
                        if (j != k && !r.pathBuild[j] && segDist(eu, ev, r.paths[j].u1, r.paths[j].v1, r.paths[j].u2, r.paths[j].v2) < 1.0f) touch = true;
                    for (auto& rd : r.roads) if (!touch && segDist(eu, ev, rd.u1, rd.v1, rd.u2, rd.v2) < rd.width / 2 + 4.0f) touch = true;
                    for (auto& B : r.buildings) if (!touch && fabsf(eu - B.u) < B.w / 2 + 2.5f && fabsf(ev - B.v) < B.d / 2 + 2.5f) touch = true;
                    if (!touch) { Log("plan: loose footpath stub %.1f %.1f - %.1f %.1f dropped", p.u1, p.v1, p.u2, p.v2); r.pathBuild[k] = 0; ++stub; changed = true; break; }
                }
            }
            if (!changed) break;
        }
        Log("plan: footpath conflicts dropped: on street %d, slant crossing %d, near junction %d, through building %d, loose stub %d",
            onRoad, slant, nearJ, inBld, stub);
    }
    for (size_t k = 0; k < r.paths.size(); ++k) if (r.pathBuild[k]) r.pathLength += fabsf(r.paths[k].u2 - r.paths[k].u1) + fabsf(r.paths[k].v2 - r.paths[k].v1);
    // streets go round steep ground: a street stops where the slope along it exceeds 15 % over 10 m (the game refuses
    // roads there, levelling helps only part of the way, see docs/internals.md)
    if (in.height && !r.roads.empty()) {
        std::vector<RoadSeg> keep;
        for (auto& s : r.roads) {
            if (s.curve) { keep.push_back(s); continue; }   // a corner arc stays whole
            float du = s.u2 - s.u1, dv = s.v2 - s.v1, len = sqrtf(du * du + dv * dv);
            int n = std::max(1, (int)(len / 5));
            std::vector<char> bad(n, 0);
            for (int k = 0; k < n; ++k) {           // step k covers [k, k+1] / n; judged over 10 m around it
                float t0 = std::max(0.0f, (k - 0.5f) / n), t1 = std::min(1.0f, (k + 1.5f) / n);
                float h0 = in.height(s.u1 + du * t0, s.v1 + dv * t0), h1 = in.height(s.u1 + du * t1, s.v1 + dv * t1);
                if (fabsf(h1 - h0) > 0.15f * std::max(1.0f, (t1 - t0) * len)) bad[k] = 1;
            }
            int k = 0;
            while (k < n) {
                if (bad[k]) { r.steepCut += len / n; ++k; continue; }
                int e = k; while (e < n && !bad[e]) ++e;
                float ta = (float)k / n, tb = (float)e / n;
                if ((tb - ta) * len >= 12) keep.push_back({ s.u1 + du * ta, s.v1 + dv * ta, s.u1 + du * tb, s.v1 + dv * tb, s.width });
                else r.steepCut += (tb - ta) * len;
                k = e;
            }
        }
        r.roads = keep;
    }
    // roads already in the game: do not lay a plan piece over one, and tie loose street ends to the nearest one
    if (!in.extRoads.empty() && !r.roads.empty()) {
        auto segDist = [](float pu, float pv, float au, float av, float bu, float bv, float& qu, float& qv) {
            float du = bu - au, dv = bv - av, l2 = du * du + dv * dv;
            float t = l2 > 0 ? std::clamp(((pu - au) * du + (pv - av) * dv) / l2, 0.0f, 1.0f) : 0.0f;
            qu = au + du * t; qv = av + dv * t;
            return sqrtf((pu - qu) * (pu - qu) + (pv - qv) * (pv - qv));
        };
        auto nearestExt = [&](float u, float v, V2& at) {
            float best = 1e9f;
            for (auto& L : in.extRoads) for (size_t k = 0; k + 1 < L.size(); ++k) {
                float qu, qv, d = segDist(u, v, L[k].u, L[k].v, L[k + 1].u, L[k + 1].v, qu, qv);
                if (d < best) { best = d; at = { qu, qv }; }
            }
            return best;
        };
        V2 tmp;
        size_t before = r.roads.size();
        r.roads.erase(std::remove_if(r.roads.begin(), r.roads.end(), [&](const RoadSeg& s) {
            // a game road running alongside within a street width already serves this piece (and the game would
            // refuse a road laid over it)
            float lim = s.width / 2 + 8;
            return nearestExt((s.u1 + s.u2) / 2, (s.v1 + s.v2) / 2, tmp) < lim && nearestExt(s.u1, s.v1, tmp) < lim + 2 && nearestExt(s.u2, s.v2, tmp) < lim + 2;
        }), r.roads.end());
        r.droppedRoads = (int)(before - r.roads.size());
        std::vector<RoadSeg> joins;
        for (size_t i = 0; i < r.roads.size(); ++i) for (int e = 0; e < 2; ++e) {
            const RoadSeg& s = r.roads[i];
            float u = e ? s.u2 : s.u1, v = e ? s.v2 : s.v1, qu, qv;
            bool loose = true;
            for (size_t j = 0; j < r.roads.size() && loose; ++j)
                if (j != i && segDist(u, v, r.roads[j].u1, r.roads[j].v1, r.roads[j].u2, r.roads[j].v2, qu, qv) < 1.5f) loose = false;
            if (!loose) continue;
            V2 at; float d = nearestExt(u, v, at);
            bool clear = d > 9 && d < 90;    // the link must not run through a building of the plan
            for (auto& b : r.buildings) {
                if (!clear) break;
                for (int k = 0; k <= 30 && clear; ++k) {
                    float t = k / 30.0f, pu = u + (at.u - u) * t, pv = v + (at.v - v) * t;
                    if (fabsf(pu - b.u) < b.w / 2 + s.width / 2 + 2 && fabsf(pv - b.v) < b.d / 2 + s.width / 2 + 2) clear = false;
                }
            }
            if (clear) joins.push_back({ u, v, at.u, at.v, s.width });
        }
        if (joins.empty()) {
            // no loose end got a link (a ring road has no ends): one link from the plan's street point nearest to a
            // game road, if that road passes within 120 m and the link crosses no building of the plan
            float bd = 1e9f; V2 pa{}, pb{}; float bw = 8;
            for (auto& s : r.roads) {
                float len = hypotf(s.u2 - s.u1, s.v2 - s.v1); int n = std::max(1, (int)(len / 5));
                for (int k = 0; k <= n; ++k) {
                    float u = s.u1 + (s.u2 - s.u1) * k / n, v = s.v1 + (s.v2 - s.v1) * k / n; V2 at;
                    float d = nearestExt(u, v, at);
                    if (d > 9 && d < bd) { bd = d; pa = { u, v }; pb = at; bw = s.width; }
                }
            }
            if (bd < 120) {
                bool clear = true;
                for (auto& b : r.buildings) for (int k = 0; k <= 40 && clear; ++k) {
                    float t = k / 40.0f, u = pa.u + (pb.u - pa.u) * t, v = pa.v + (pb.v - pa.v) * t;
                    if (fabsf(u - b.u) < b.w / 2 + bw / 2 + 2 && fabsf(v - b.v) < b.d / 2 + bw / 2 + 2) clear = false;
                }
                if (clear) joins.push_back({ pa.u, pa.v, pb.u, pb.v, bw });
            }
        }
        r.joinedRoads = (int)joins.size();
        r.roads.insert(r.roads.end(), joins.begin(), joins.end());
    }
    {
    // A driveway that meets a street at its dead end makes a right-angle bend there, and the game refuses that (in-game
    // log v0.56: every refused street / driveway piece ended on a dead-end node, a T in the middle of a street was
    // accepted). Such a street is carried on 12 m past the driveway so the join becomes a T.
    for (auto& dr : r.drives) for (int e = 0; e < 2; ++e) {
        float pu = e ? dr.u2 : dr.u1, pv = e ? dr.v2 : dr.v1;
        for (size_t k = 0; k < r.roads.size(); ++k) {
            RoadSeg& rd = r.roads[k];
            if (rd.curve) continue;
            for (int f = 0; f < 2; ++f) {
                float eu = f ? rd.u2 : rd.u1, ev = f ? rd.v2 : rd.v1;
                { float du0 = rd.u2 - rd.u1, dv0 = rd.v2 - rd.v1, l2 = du0 * du0 + dv0 * dv0;   // the driveway must meet this piece
                  float t = l2 > 0 ? std::clamp(((pu - rd.u1) * du0 + (pv - rd.v1) * dv0) / l2, 0.0f, 1.0f) : 0;
                  if (hypotf(rd.u1 + du0 * t - pu, rd.v1 + dv0 * t - pv) > 1.0f) continue; }
                float dEnd = hypotf(eu - pu, ev - pv);
                if (dEnd > 12.5f) continue;   // the builder drops street cuts < 12 m from a node: the join slides onto the dead end
                int ends = 0;                      // other street pieces ending here: then it is a junction, not a dead end
                for (auto& o : r.roads) { if (&o == &rd) continue; if (hypotf(o.u1 - eu, o.v1 - ev) < 1 || hypotf(o.u2 - eu, o.v2 - ev) < 1) ++ends; }
                if (ends) continue;
                float du = f ? rd.u2 - rd.u1 : rd.u1 - rd.u2, dv = f ? rd.v2 - rd.v1 : rd.v1 - rd.v2, L = hypotf(du, dv);
                if (L < 1) continue;
                du /= L; dv /= L;
                float ext = 13.0f - dEnd, nu = eu + du * ext, nv = ev + dv * ext;
                bool hit = false;
                for (auto& b : r.buildings)
                    for (int t = 1; t <= (int)ext && !hit; ++t) {
                        float qu = eu + du * t, qv = ev + dv * t;
                        if (fabsf(qu - b.u) < b.w / 2 + rd.width / 2 && fabsf(qv - b.v) < b.d / 2 + rd.width / 2) hit = true;
                    }
                if (hit) { Log("plan: driveway at a dead end u %.0f v %.0f, no room to carry the street on", eu, ev); continue; }
                if (f) { rd.u2 = nu; rd.v2 = nv; } else { rd.u1 = nu; rd.v1 = nv; }   // the same piece made longer: no node at the old end
                Log("plan: street carried on %.0f m past its dead end u %.0f v %.0f (driveway %.1f m from it)", ext, eu, ev, dEnd);
                goto nextEnd;
            }
        }
        nextEnd:;
    }
    }
    {   // An L-corner - exactly two street ends meeting at an angle, no arc - is a kink the game refuses (in-game: both
        // streets refused on clear flat ground, no variant accepted). One of them is carried on 13 m past the corner, so
        // the corner becomes a T; if a building is in the way the other one is tried.
        for (size_t i = 0; i < r.roads.size(); ++i) for (int e = 0; e < 2; ++e) {
            RoadSeg& A = r.roads[i];
            if (A.curve) continue;
            float pu = e ? A.u2 : A.u1, pv = e ? A.v2 : A.v1;
            int ends = 0, other = -1, oe = 0; bool mid = false;
            for (size_t k = 0; k < r.roads.size(); ++k) {
                if (k == i) continue;
                const RoadSeg& O = r.roads[k];
                for (int f = 0; f < 2; ++f) if (hypotf((f ? O.u2 : O.u1) - pu, (f ? O.v2 : O.v1) - pv) < 1.0f) { ++ends; other = (int)k; oe = f; }
                float du = O.u2 - O.u1, dv = O.v2 - O.v1, l2 = du * du + dv * dv;
                if (l2 > 1) { float t = ((pu - O.u1) * du + (pv - O.v1) * dv) / l2; if (t > 0.05f && t < 0.95f && hypotf(O.u1 + du * t - pu, O.v1 + dv * t - pv) < 1.0f) mid = true; }
            }
            if (ends != 1 || mid || r.roads[other].curve) continue;
            const RoadSeg& O = r.roads[other];
            float au = e ? A.u2 - A.u1 : A.u1 - A.u2, av = e ? A.v2 - A.v1 : A.v1 - A.v2, al = hypotf(au, av);
            float ou2 = oe ? O.u2 - O.u1 : O.u1 - O.u2, ov2 = oe ? O.v2 - O.v1 : O.v1 - O.v2, ol = hypotf(ou2, ov2);
            if (al < 1 || ol < 1 || (au * ou2 + av * ov2) / (al * ol) < -0.94f) continue;     // straight on: no corner
            auto tryExt = [&](RoadSeg& S, int se, float du, float dv) {
                du /= hypotf(du, dv); dv /= hypotf(du, dv) > 0 ? 1 : 1;
                float l = hypotf(du, dv); du /= l; dv /= l;
                float eu = (se ? S.u2 : S.u1) + du * 13, ev = (se ? S.v2 : S.v1) + dv * 13;
                if (!PolyContains(in.poly, eu, ev)) return false;
                for (auto& b : r.buildings) for (int t = 1; t <= 13; ++t) {
                    float qu = (se ? S.u2 : S.u1) + du * t, qv = (se ? S.v2 : S.v1) + dv * t;
                    if (fabsf(qu - b.u) < b.w / 2 + S.width / 2 && fabsf(qv - b.v) < b.d / 2 + S.width / 2) return false;
                }
                if (se) { S.u2 = eu; S.v2 = ev; } else { S.u1 = eu; S.v1 = ev; }
                return true;
            };
            bool ok = tryExt(r.roads[i], e, au, av);
            if (!ok) ok = tryExt(r.roads[other], oe, ou2, ov2);
            Log("plan: L-corner of two streets at u %.0f v %.0f %s", pu, pv, ok ? "made a T (one street carried on 13 m)" : "left (no room)");
        }
    }
    for (auto& p : r.drives) r.roadLength += fabsf(p.u2 - p.u1) + fabsf(p.v2 - p.v1);
    for (auto& p : r.roads) r.roadLength += fabsf(p.u2 - p.u1) + fabsf(p.v2 - p.v1);

    // walking distances along the planned lines (not straight / Manhattan): to the nearest stop and the norm services
    WalkNet walk(r);
    std::vector<float> wStop = walk.From(r, [&](size_t k) { return r.buildings[k].stop; });
    static const char* kNormCat[3] = { "SHOP", "KINDERGARTEN", "SCHOOL" };
    std::vector<float> wNorm[3];
    for (int k = 0; k < 3; ++k) wNorm[k] = walk.From(r, [&](size_t i) { return all[r.buildings[i].type].category == kNormCat[k]; });
    bool anyStopBld = false;
    for (auto& b : r.buildings) anyStopBld = anyStopBld || b.stop;
    for (auto& b : r.buildings) {
        const BuildingType& t = all[b.type];
        size_t bi = &b - r.buildings.data();
        bool living = t.category == "LIVING";
        if (living) { r.capacity += t.capacity; ++r.houses; } else { ++r.services; r.jobs += t.workers; }

        if (in.height) {        // levelling: pad at the mean height, earth volumes from a 3x3 sample
            float h[9], sum = 0; int k = 0;
            for (int a = -1; a <= 1; ++a) for (int c = -1; c <= 1; ++c) { h[k] = in.height(b.u + a * b.w / 3, b.v + c * b.d / 3); sum += h[k++]; }
            b.pad = sum / 9;
            float cell = b.w * b.d / 9;
            for (float hv : h) { if (hv > b.pad) b.cut += (hv - b.pad) * cell; else b.fill += (b.pad - hv) * cell; }
            r.cut += b.cut; r.fill += b.fill;
        }
        if (!living) continue;
        if (!r.stops.empty()) {
            float best = 1e9f;
            if (anyStopBld && wStop[bi] >= 0) best = wStop[bi];
            else {      // no stop building in the plan, or the house is not joined to the planned lines: straight estimate
                for (auto& s : r.stops) best = std::min(best, fabsf(b.u - s.u) + fabsf(b.v - s.v));
                if (anyStopBld) ++r.walkUnjoined;
            }
            r.maxWalkToStop = std::max(r.maxWalkToStop, best);
            if (best > in.walkRadius) { b.tooFar = true; ++r.farHouses; }
        }
        static const char* kNorm[3] = { "SHOP", "KINDERGARTEN", "SCHOOL" };
        for (int k = 0; k < 3; ++k) {
            float best = wNorm[k][bi];
            if (best < 0) for (auto& s : r.buildings) if (all[s.type].category == kNorm[k]) {   // not joined: straight estimate
                float dist = fabsf(b.u - s.u) + fabsf(b.v - s.v);
                if (best < 0 || dist < best) best = dist;
            }
            if (k == 0) r.maxWalkToShop = std::max(r.maxWalkToShop, best);
            if (best < 0) continue;
            b.normD[k] = best;
            r.normWalk[k] = std::max(r.normWalk[k], best);
            if (best > NormRadius(kNorm[k])) ++r.normFar[k];
        }
    }

    // Coverage: houses take water, heat and power from a node within its service radius, no line to the house itself.
    // Load, the way the game counts it: each building's demand is shared evenly by the nodes that reach it.
    for (int k = 0; k < 4; ++k) {
        if (!in.utilBuild[k]) continue;
        std::vector<float> load(r.utilNodes[k].size(), 0.0f);
        for (auto& b : r.buildings) {
            if (b.net >= 0 && !(k == 3 && b.net == 2)) continue;     // heat nodes draw power too
            int reach = 0;
            for (auto& nd : r.utilNodes[k]) if (hypotf(nd.u - b.u, nd.v - b.v) <= in.utilRadius[k]) ++reach;
            bool ext = false;
            for (auto& e : in.extNodes[k]) if (hypotf(e.u - b.u, e.v - b.v) <= in.utilRadius[k]) ext = true;
            if (!reach) { if (!ext) ++r.utilUncovered[k]; continue; }
            float dem = Demand(all[b.type], in.utilPerPerson[k], k);
            r.utilDemand[k] += dem;
            for (size_t i = 0; i < r.utilNodes[k].size(); ++i)
                if (hypotf(r.utilNodes[k][i].u - b.u, r.utilNodes[k][i].v - b.v) <= in.utilRadius[k]) load[i] += dem / reach;
        }
        if (in.utilNodeCap[k] > 0)
            for (float l : load) {
                float f = l / in.utilNodeCap[k];
                r.utilMaxLoad[k] = std::max(r.utilMaxLoad[k], f);
                if (f > 0.9f) ++r.utilOverloaded[k];
            }
    }
    return r;
}

// What a building asks of a network: residents, or the workers of a service building, times the per-person norm.
// k = 2 heat, 3 power: the game's own per-type values (catalog); water and sewage: per-person guess
float Demand(const BuildingType& t, float, int k) {
    return k == 0 ? t.waterLoad : k == 1 ? t.sewageLoad : k == 2 ? t.heatLoad : t.powerLoad;
}

// Utility nodes are few and central: a dry layout without them shows where the buildings stand, a greedy cover picks
// the spots (the building that brings most uncovered ones into reach, radius less an allowance for the shift the
// inserted nodes cause), then the real layout puts a node next to each chosen spot.
// Walking radii of the Soviet micro-district norms (SNiP II-60-75, Shkvarikov 1963): kindergarten 350 m, school
// 500 m, daily shop 300-500 m (400 used). 0 = no norm.
float NormRadius(const std::string& cat) {
    if (cat == "KINDERGARTEN") return 350; if (cat == "SCHOOL") return 500; if (cat == "SHOP") return 400; return 0;
}

static PlanResult MakePlanOnce(const PlanInput& inRaw) {
    DIAG_SCOPE("plan.MakePlan");
    PlanInput in = inRaw;       // node capacities from the game's formulas for the node types the plan uses
    for (auto& t : catalog::All()) {
        if (t.id == "heating_endstation_small" && t.heatCap > 0) in.utilNodeCap[2] = t.heatCap;
        if (t.id == "eletric_substation" && t.powerCap > 0) in.utilNodeCap[3] = t.powerCap;
    }
    if (in.servicePop <= 0 && in.services) {
        // services for the residents that really fit: typing 34 700 people into a plot for 1 000 gave 14 kindergartens
        // and pushed the houses out (v0.44.0 report)
        PlanInput probe = in;
        for (int k = 0; k < 4; ++k) probe.utilBuild[k] = false;
        probe.servicePop = 1;                           // one of each service while measuring
        probe.boiler = false;
        int cap = std::max(1, MakePlanImpl(probe, nullptr).capacity);
        in.servicePop = in.fillAll ? cap : std::min(in.population, cap);
        // the services for that many take room from the houses: measure again with them in place, so raising the
        // number of residents never makes the plan hold fewer (7 200 typed gave 1 800 places, 6 500 gave 4 000)
        probe.servicePop = in.servicePop;
        int cap2 = std::max(1, MakePlanImpl(probe, nullptr).capacity);
        in.servicePop = std::min(in.servicePop, cap2);
    }
    bool any = false;
    for (int k = 0; k < 4; ++k) any = any || in.utilBuild[k];
    if (!any) return MakePlanImpl(in, nullptr);
    const auto& all = catalog::All();
    PlanInput dry = in;
    for (int k = 0; k < 4; ++k) dry.utilBuild[k] = false;
    PlanResult cur = MakePlanImpl(dry, nullptr), best;
    int bestScore = 1 << 30;
    // the nodes take room in the rows and push later buildings along, so the spots are picked again on the layout
    // that already holds them, a few times; the layout with the fewest buildings out of reach (then the fewest nodes) wins
    int extra[4] = {};       // more nodes than the load needs on average, after a pass left one over 90 %
    for (int pass = 0; pass < 6; ++pass) {
        std::vector<V2> sites[4];
        std::vector<const Placed*> bs;
        for (auto& b : cur.buildings) if (b.net < 0 && !b.stop) bs.push_back(&b);   // stops are not in the rows: no node can follow them
        const size_t n = bs.size();
        // A node needs a road for its vehicles: it may only follow a building of a row that faces a street, so its
        // driveway is a short stub to that street, not a loop round the rows that cuts footpaths off.
        std::vector<char> streetSide(n, 1);
        {
            bool anyStreet = false;
            for (auto& rd : cur.roads) if (fabsf(rd.v1 - rd.v2) < 0.01f) anyStreet = true;
            if (anyStreet)
                for (size_t b = 0; b < n; ++b) {
                    float gapToStreet = 1e9f;
                    for (auto& rd : cur.roads) {
                        if (fabsf(rd.v1 - rd.v2) < 0.01f && bs[b]->u > std::min(rd.u1, rd.u2) && bs[b]->u < std::max(rd.u1, rd.u2))
                            gapToStreet = std::min(gapToStreet, fabsf(bs[b]->v - rd.v1) - bs[b]->d / 2 - rd.width / 2);
                        if (fabsf(rd.u1 - rd.u2) < 0.01f && bs[b]->v > std::min(rd.v1, rd.v2) && bs[b]->v < std::max(rd.v1, rd.v2))
                            gapToStreet = std::min(gapToStreet, fabsf(bs[b]->u - rd.u1) - bs[b]->w / 2 - rd.width / 2);
                    }
                    streetSide[b] = gapToStreet < 14.0f;
                }
        }
        for (int k = 0; k < 4; ++k) {
            if (!in.utilBuild[k]) continue;
            const float R = std::max(40.0f, in.utilRadius[k] - 15.0f);
            std::vector<char> covered(n, 0);
            size_t left = n;
            // nodes that already stand (the player's own) serve what they reach; no new node there
            for (auto& e : in.extNodes[k])
                for (size_t b = 0; b < n; ++b) if (!covered[b] && hypotf(bs[b]->u - e.u, bs[b]->v - e.v) <= in.utilRadius[k]) { covered[b] = 1; --left; }
            while (left > 0 && sites[k].size() < 60) {
                // the spot that reaches most; among equals the one nearest the middle of what is still uncovered, so
                // a node stands in the centre of the district, not at its first house
                float mu = 0, mv = 0; int mn = 0;
                for (size_t b = 0; b < n; ++b) if (!covered[b]) { mu += bs[b]->u; mv += bs[b]->v; ++mn; }
                if (mn) { mu /= mn; mv /= mn; }
                int pick = -1, pickN = 0; float pickD = 1e9f;
                for (size_t c = 0; c < n; ++c) {
                    if (!streetSide[c]) continue;
                    int cnt = 0;
                    for (size_t b = 0; b < n; ++b) if (!covered[b] && hypotf(bs[b]->u - bs[c]->u, bs[b]->v - bs[c]->v) <= R) ++cnt;
                    float d = hypotf(bs[c]->u - mu, bs[c]->v - mv);
                    if (cnt > pickN || (cnt == pickN && cnt > 0 && d < pickD)) { pickN = cnt; pick = (int)c; pickD = d; }
                }
                if (pick < 0) break;
                sites[k].push_back({ bs[pick]->u, bs[pick]->v });
                for (size_t b = 0; b < n; ++b) if (!covered[b] && hypotf(bs[b]->u - bs[pick]->u, bs[b]->v - bs[pick]->v) <= R) { covered[b] = 1; --left; }
            }
            // enough nodes for the load: the game warns above 90 % of a node's capacity; extra nodes go to the
            // buildings farthest from the chosen ones, so that the demand is shared out
            if (in.utilNodeCap[k] > 0 && !sites[k].empty()) {
                float dem = 0;
                for (size_t b = 0; b < n; ++b) dem += Demand(all[bs[b]->type], in.utilPerPerson[k], k);
                size_t need = (size_t)ceilf(dem / (0.8f * in.utilNodeCap[k])) + extra[k];   // 80 % (user: too many nodes at 60 %; an overloaded plan still adds one via extra[]) - was 60 %: one node read 109 % in the game at 85 % planning
                while (sites[k].size() < need && sites[k].size() < 60) {
                    int farIdx = -1; float farD = -1;
                    for (size_t b = 0; b < n; ++b) {
                        if (!streetSide[b]) continue;
                        float d = 1e9f;
                        for (auto& st : sites[k]) d = std::min(d, hypotf(bs[b]->u - st.u, bs[b]->v - st.v));
                        if (d > farD) { farD = d; farIdx = (int)b; }
                    }
                    if (farIdx < 0 || farD < 1.0f) break;
                    sites[k].push_back({ bs[farIdx]->u, bs[farIdx]->v });
                }
            }
        }
        cur = MakePlanImpl(in, sites);
        int score = 0;
        for (int k = 0; k < 4; ++k) score += (cur.utilUncovered[k] + cur.utilOverloaded[k]) * 1000;
        for (auto& b : cur.buildings) if (b.net >= 0) ++score;
        if (score < bestScore) { bestScore = score; best = cur; }
        for (int k = 0; k < 4; ++k) if (cur.utilOverloaded[k]) ++extra[k];
        if (score < 1000) break;
    }
    return best;
}

// Auto stops are spread by straight cover; the walk along the planned lines is longer. While houses are still out of
// walking reach of every stop, the stops are spread again with a smaller cover radius (a few rounds).
static PlanResult MakePlanWhole(const PlanInput& inRaw) {
    PlanInput in = inRaw;
    auto t0 = std::chrono::steady_clock::now();
    PlanResult r = MakePlanOnce(in);
    // one whole plan's time: the norm rounds below each make a whole plan again; on a big district they run when a
    // plan is quick (micro-districts of 118 ha: ~8 s), not on a slow one (a 49 ha village: ~4 min)
    const double planSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    Log("plan: first whole plan %.1f s (%.1f s since the start)", planSec, std::chrono::duration<double>(std::chrono::steady_clock::now() - g_planStart).count());
    // mirrored houses the plan found no footpath to are put back unmirrored (in-game village: 11 entrances unjoined
    // plain, 14-15 with mirrored houses; the entrance positions matched the game's)
    for (int round = 0; round < 2 && in.houseMirror && !r.mirrorNoPath.empty(); ++round) {
        in.noMirror.insert(in.noMirror.end(), r.mirrorNoPath.begin(), r.mirrorNoPath.end());
        PlanResult t = MakePlanOnce(in);
        Log("mirror: %d mirrored houses without a footpath put back plain -> no footpath %d (was %d)", (int)r.mirrorNoPath.size(), t.noPath, r.noPath);
        if (t.noPath <= r.noPath) r = t; else break;
    }
    // houses past the shop / kindergarten / school norm: more of that service while that helps (districts up to ~60 ha -
    // each round is a whole plan); kindergartens and schools were left past the norm before (roadmap v0.111.0)
    {   float area = 0; for (size_t i = 0; i < in.poly.size(); ++i) { const V2 &a = in.poly[i], &b = in.poly[(i + 1) % in.poly.size()]; area += a.u * b.v - b.u * a.v; }
        area = fabsf(area) / 2;
        static const char* kWhat[3] = { "shops", "kindergartens", "schools" };
        static const char* kNorm3[3] = { "SHOP", "KINDERGARTEN", "SCHOOL" };
        auto farSum = [](const PlanResult& x) { return x.normFar[0] + x.normFar[1] + x.normFar[2]; };
        auto unc = [](const PlanResult& x) { return x.utilUncovered[0] + x.utilUncovered[1] + x.utilUncovered[2] + x.utilUncovered[3]; };
        const int kMax[3] = { 6, 4, 3 };
        std::vector<V2> dead[3];        // cluster points where the slot changed nothing (no street row there)
        // a round is kept when that kind and all kinds together have fewer houses past their norm and enough places;
        // houses left without a utility node may grow by a third of the gain at most (the nodes move with the plan:
        // on 132 ha every round shifted 6-20 houses out of reach and none was kept - kindergartens 210 -> 159 refused)
        auto better = [&](const PlanResult& t, const PlanResult& b, int k) {
            int gain = farSum(b) - farSum(t);
            return t.normFar[k] < b.normFar[k] && gain > 0 && unc(t) <= unc(b) + gain / 3 && t.capacity * 100 >= b.capacity * 95;
        };
        // the whole plan with its rounds takes at most ~1 min (user, 2026-11-29: "no more than 1 minute"): rounds stop at 50 s (in-game a 118 ha plan takes ~8 s)
        auto inTime = [&]() { return std::chrono::duration<double>(std::chrono::steady_clock::now() - g_planStart).count() + planSec < 55; };   // from the start of the whole MakePlan   // the next round must also end in time
        // Steady results (user, 2026-11-30): the kinds took their rounds in turn - shops first - and when the time ran
        // out the schools got none (in-game 61 or 134 houses past the school norm from run to run). Each round now goes
        // to the kind with the most houses past its norm; a kind leaves when a round no longer helps it.
        int roundsLeft[3]; bool kindDone[3] = { false, false, false };
        for (int k = 0; k < 3; ++k) roundsLeft[k] = 2 * kMax[k] * std::max(1, (int)(area / 500000));
        const bool roundsOk = !getenv("NOROUNDS") && (area < 600000 || (planSec < 25 && area < 4000000));
        while (roundsOk && inTime()) {
            int k = -1;
            for (int q = 0; q < 3; ++q) if (!kindDone[q] && roundsLeft[q] > 0 && r.normFar[q] > 0 && (k < 0 || r.normFar[q] > r.normFar[k])) k = q;
            if (k < 0) break;
            --roundsLeft[k];
            {
                // the house past the norm with most others past it around: a small one of that kind in a street-row
                // house slot near it (the rest of the plan stays where it was); else one more in the pool
                const float R = NormRadius(kNorm3[k]);
                // clusters of houses past the norm, most houses first, centres apart; up to 3 are tried (a slot that
                // shifts the rows so that utility nodes stop reaching some buildings is not taken)
                std::vector<std::pair<int, V2>> cl;
                for (auto& h : r.buildings) if (h.normD[k] > R) {
                    int n = 0;
                    for (auto& o : r.buildings) if (o.normD[k] > R && fabsf(o.u - h.u) + fabsf(o.v - h.v) < 0.5f * R) ++n;
                    cl.push_back({ n, V2{ h.u, h.v } });
                }
                std::stable_sort(cl.begin(), cl.end(), [](const std::pair<int, V2>& x, const std::pair<int, V2>& y) { return x.first > y.first; });
                std::vector<std::pair<int, V2>> cand;
                for (auto& c : cl) {
                    bool apart = true;
                    for (auto& d : cand) if (fabsf(c.second.u - d.second.u) + fabsf(c.second.v - d.second.v) < 0.5f * R) apart = false;
                    for (auto& d : dead[k]) if (fabsf(c.second.u - d.u) + fabsf(c.second.v - d.v) < 0.2f * R) apart = false;
                    if (apart) cand.push_back(c);
                    if (cand.size() >= 3) break;
                }
                // places wanted near a point: residents of the houses past the norm within half the norm x the share of
                // them using that kind (shop 25 % at once, kindergarten 10 %, school 12 % - as the demand sizing)
                const float kShare[3] = { 0.25f, 0.10f, 0.12f };
                auto needAt = [&](V2 p) {
                    float res = 0;
                    for (auto& o : r.buildings) if (o.normD[k] > R && fabsf(o.u - p.u) + fabsf(o.v - p.v) < 0.5f * R) res += catalog::All()[o.type].capacity;
                    return res * kShare[k];
                };
                int small = -1;
                int add = 0;
                PlanResult t;
                bool tried = false;
                for (auto& c : cand) {
                    if (tried || !inTime()) break;      // each try is a whole plan: the time is checked before each
                    const V2 at = c.second; const int bestN = c.first;
                    small = PickNormType(in, kNorm3[k], needAt(at));
                    if (small < 0) break;
                    in.forceSvc.push_back({ at, small });
                    t = MakePlanOnce(in); tried = true;
                    Log("[%.0f s] %s: %d houses past the norm (max %.0f m) -> %s in a house slot near %.0f %.0f (%d past there): %d past, max %.0f m; all kinds %d -> %d, uncovered %d -> %d, places %d -> %d", std::chrono::duration<double>(std::chrono::steady_clock::now() - g_planStart).count(),
                        kWhat[k], r.normFar[k], r.normWalk[k], catalog::All()[small].id.c_str(), at.u, at.v, bestN, t.normFar[k], t.normWalk[k], farSum(r), farSum(t), unc(r), unc(t), r.capacity, t.capacity);
                    if (!(better(t, r, k))) { in.forceSvc.pop_back(); tried = false; if (t.normFar[k] == r.normFar[k] && farSum(t) == farSum(r)) dead[k].push_back(at); }
                }
                if (!tried && !inTime()) break;      // the while: out of time
                if (!tried) {
                add = std::clamp(r.normFar[k] / 40, 1, k == 0 ? 6 : 2);
                {   float res = 0;
                    for (auto& o : r.buildings) if (o.normD[k] > R) res += catalog::All()[o.type].capacity;
                    in.extraNeed[k] = res * kShare[k] / (in.extraNorm[k] + add);
                }
                in.extraNorm[k] += add;
                t = MakePlanOnce(in);
                Log("[%.0f s] %s: %d houses past the norm (max %.0f m) -> %d more: %d past, max %.0f m", std::chrono::duration<double>(std::chrono::steady_clock::now() - g_planStart).count(), kWhat[k], r.normFar[k], r.normWalk[k], in.extraNorm[k], t.normFar[k], t.normWalk[k]);
                if (better(t, r, k)) r = t; else { in.extraNorm[k] -= add; kindDone[k] = true; }
                } else r = t;
            }
        }
    }
    if (!in.autoStops || in.stopType < 0) return r;
    // only when many houses are out of reach: 9 far houses of 106 gave 3 stops for 600 residents (user: "very strange")
    for (int round = 0; round < 3 && r.farHouses * 100 > std::max(1, r.houses) * 15; ++round) {
        in.stopCover -= 0.1f;
        PlanResult t = MakePlanOnce(in);
        Log("auto stops: %d houses farther than %.0f m on foot, cover %.1f -> %d stops, %d far", r.farHouses, in.walkRadius, in.stopCover, (int)t.stops.size(), t.farHouses);
        if (t.farHouses < r.farHouses) r = t;
    }
    return r;
}

static float PolyAreaOf(const std::vector<V2>& p) {
    float a = 0; for (size_t i = 0; i < p.size(); ++i) { const V2 &x = p[i], &y = p[(i + 1) % p.size()]; a += x.u * y.v - y.u * x.v; }
    return fabsf(a) / 2;
}
// The outline cut to a rectangle (Sutherland-Hodgman, one edge of the rectangle at a time)
static std::vector<V2> ClipToRect(const std::vector<V2>& poly, float u0, float v0, float u1, float v1) {
    std::vector<V2> out = poly;
    for (int e = 0; e < 4 && !out.empty(); ++e) {
        auto in = [&](V2 p) { return e == 0 ? p.u >= u0 : e == 1 ? p.u <= u1 : e == 2 ? p.v >= v0 : p.v <= v1; };
        auto cut = [&](V2 a, V2 b) {
            float t = e == 0 ? (u0 - a.u) / (b.u - a.u) : e == 1 ? (u1 - a.u) / (b.u - a.u) : e == 2 ? (v0 - a.v) / (b.v - a.v) : (v1 - a.v) / (b.v - a.v);
            return V2{ a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t };
        };
        std::vector<V2> src; src.swap(out);
        for (size_t i = 0; i < src.size(); ++i) {
            V2 a = src[i], b = src[(i + 1) % src.size()];
            if (in(b)) { if (!in(a)) out.push_back(cut(a, b)); out.push_back(b); }
            else if (in(a)) out.push_back(cut(a, b));
        }
    }
    return out;
}

// A district far bigger than its residents need (user, 2026-11-29: "I select almost the whole map for ~20 000 people
// and nothing is planned"): the footpath search grid stops at ~1.1 x 1.1 km, so every house lost its entrance path
// and was dropped, and each whole-area pass took minutes. The plan takes only the part the residents need - a
// rectangle round the street and its stops, cut to the outline - and widens it while they do not fit.
static PlanResult MakePlanSized(const PlanInput& inRaw);
// Village service rows cost house lots: when the residents then do not fit, the plan without them is made too and the
// one with more places wins (equal places: the one with fewer houses past the shop / kindergarten / school norms)
PlanResult MakePlan(const PlanInput& inRaw) {
    g_planStart = std::chrono::steady_clock::now();
    PlanResult r = MakePlanSized(inRaw);
    auto fits = [&](const PlanResult& x) { return x.capacity >= inRaw.population * 0.95f; };
    if (inRaw.fillAll || fits(r)) return r;
    PlanInput used = inRaw;
    if (inRaw.layout == 2 && !inRaw.noServiceRows) {
        PlanInput in = inRaw; in.noServiceRows = true;
        PlanResult t = MakePlanSized(in);
        auto far3 = [](const PlanResult& x) { return x.normFar[0] + x.normFar[1] + x.normFar[2]; };
        Log("plan: village with service rows %d places, %d past the norms; without %d places, %d past", r.capacity, far3(r), t.capacity, far3(t));
        if (t.capacity > r.capacity || (t.capacity == r.capacity && far3(t) < far3(r))) { r = t; used = in; }
    }
    // a small district: one city hall, university, hospital... each took the houses' room (4.9 ha for 600: 300 places)
    bool any = false;
    if (inRaw.services) for (auto& s : *inRaw.services) any = any || (s.enabled && s.typeIndex >= 0 && CityLevel(s, inRaw.population));
    if (fits(r) || !any) return r;
    used.localOnly = true;
    PlanResult t = MakePlanSized(used);
    Log("plan: with town-wide services %d places, without %d", r.capacity, t.capacity);
    if (t.capacity <= r.capacity) return r;
    t.localOnly = true;
    return t;
}
static PlanResult MakePlanSized(const PlanInput& inRaw) {
    if (inRaw.fillAll || inRaw.poly.size() < 3 || inRaw.population <= 0) return MakePlanWhole(inRaw);
    const float full = PolyAreaOf(inRaw.poly);
    const float dens = inRaw.layout == 2 ? 110.0f : 220.0f;          // residents per ha with streets and services (village 6000 on 49 ha)
    float need = inRaw.population / dens * 10000 * 1.3f;
    if (full < need * 1.6f) return MakePlanWhole(inRaw);
    float minU = 1e9f, maxU = -1e9f, minV = 1e9f, maxV = -1e9f;
    for (auto& p : inRaw.poly) { minU = std::min(minU, p.u); maxU = std::max(maxU, p.u); minV = std::min(minV, p.v); maxV = std::max(maxV, p.v); }
    float cu = (minU + maxU) / 2, cv = inRaw.roadV > minV && inRaw.roadV < maxV ? inRaw.roadV : (minV + maxV) / 2;
    if (!inRaw.stopsU.empty()) { cu = 0; for (float s : inRaw.stopsU) cu += s / inRaw.stopsU.size(); }
    PlanResult best;
    // the part is stretched along the main street (user, 2026-11-29: "norms and stops" - a 1.1 km square left 81 houses
    // more than 400 m from a stop on that street): at most ~0.9 of the walking radius to either side of it, longer along
    float halfV = std::max(150.0f, inRaw.walkRadius * 0.9f);
    // microdistricts: deep enough for one parallel street on each side (it is laid only 1.6 spacings from the edge;
    // in-game 250 m spacing in a +-360 m band gave no parallel street, so no stops off the main street)
    if (inRaw.layout == 1 && inRaw.streetSpacing >= 80) halfV = std::max(halfV, 1.6f * inRaw.streetSpacing + 30);
    for (int grow = 0; grow < 5; ++grow, need *= 1.5f) {
        float hv = std::min(halfV, sqrtf(need) / 2), hu = need / (4 * hv), a = 0;
        std::vector<V2> part;
        for (int it = 0; it < 20; ++it) {
            part = ClipToRect(inRaw.poly, cu - hu, cv - hv, cu + hu, cv + hv);
            a = PolyAreaOf(part);
            if (a >= need || a >= full * 0.97f) break;
            if (cu - hu > minU && cu + hu < maxU) hu *= 1.12f; else hv *= 1.12f;     // along first, deeper when the outline ends
        }
        if (a >= full * 0.8f || part.size() < 3) break;
        PlanInput in = inRaw; in.poly = part;
        in.stopsAllStreets = in.layout == 1;
        // stops along the main street a walk apart (~1.6 radius), where the player has none
        if (in.stopType >= 0 && !in.autoStops && in.roadType != 0) {
            const float gapU = (in.layout == 1 ? 1.0f : 1.6f) * in.walkRadius;   // microdistricts: stops on every street, columns closer
            // columns spread evenly over the whole width (from the player's first stop the ends were left 370 m
            // from any stop); a column near a stop of the player's is left to that stop
            const float w = 2 * hu - 40; const int nc = std::max(1, (int)ceilf(w / gapU));
            for (int c = 0; c < nc; ++c) {
                float u = cu - hu + 20 + w * (c + 0.5f) / nc;
                bool have = false; for (float s : inRaw.stopsU) if (fabsf(s - u) < 60) have = true;   // only where it would stand on it
                if (!have) in.stopsU.push_back(u);
            }
            std::sort(in.stopsU.begin(), in.stopsU.end());
        }
        Log("plan: %.0f ha for %d residents - planning %.0f ha of the %.0f ha selected (%.0f x %.0f m round %.0f %.0f), %d stops",
            full / 10000, inRaw.population, a / 10000, full / 10000, 2 * hu, 2 * hv, cu, cv, (int)in.stopsU.size());
        best = MakePlanWhole(in);
        if (best.capacity >= inRaw.population * 0.95f) return best;
        Log("plan: %d places of %d - wider", best.capacity, inRaw.population);
    }
    return MakePlanWhole(inRaw);
}

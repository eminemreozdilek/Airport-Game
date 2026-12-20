// clearance.cpp - geometric rules shared by the tower, the design hints and the tests: how two
// runways depend on each other, and whether the wings of a taxiing aircraft clear what stands
// beside a taxi path.
#include "airport.h"
#include <algorithm>
#include <cmath>

// ---------------------------------------------------------------- runways side by side

int runwayRelationOf(const Runway& a, const Runway& b, float* spacing) {
    if (spacing) *spacing = 0;
    if (a.length() < 1 || b.length() < 1) return 0;
    if (std::fabs(dot(a.dir(), b.dir())) > std::cos(rad(15.0f))) {
        float sp = std::fabs(cross(a.dir(), (b.a + b.b) * 0.5f - a.a));
        if (spacing) *spacing = sp;
        // side by side over part of their length, or one behind the other
        float u0 = dot(b.a - a.a, a.dir()), u1 = dot(b.b - a.a, a.dir());
        bool beside = std::max(u0, u1) > -500 && std::min(u0, u1) < a.length() + 500;
        if (sp < (a.width + b.width) * 0.5f + 30) return segSegDist(a.a, a.b, b.a, b.b) < (a.width + b.width) * 0.5f + 30 ? 1 : 0;
        if (beside) return sp < 760 ? 2 : sp < 1035 ? 3 : 4;
        return 0;
    }
    return segSegDist(a.a, a.b, b.a, b.b) < (a.width + b.width) * 0.5f + 600 ? 1 : 0;   // they cross, or their flight paths do
}

const char* runwayRelationName(int rel) {
    switch (rel) {
        case 1: return "THEY CROSS (OR THEIR FLIGHT PATHS DO): ONE LANDING OR TAKE-OFF AT A TIME ON THE TWO";
        case 2: return "PARALLEL, LESS THAN 760 M APART: WAKE SPACING AS IF ONE RUNWAY";
        case 3: return "PARALLEL, 760-1035 M APART: APPROACHES STAGGERED BY 30 S";
        case 4: return "PARALLEL, 1035 M OR MORE APART: INDEPENDENT";
        default: return "INDEPENDENT";
    }
}

// ---------------------------------------------------------------- wings beside a taxi path

float codeMaxSpan(char code) {
    switch (code) {
        case 'A': return 15;
        case 'B': return 24;
        case 'C': return 36;
        case 'D': return 52;
        case 'E': return 65;
        default: return 80;
    }
}

float wingClearNeed(char code, bool apron) {
    // half the code's largest wingspan + 4.5 m (A-C) / 7.5 m (D-F) on an apron, + 8 / 11 m elsewhere
    // (ICAO), each rounded up to the next 5 m - but code F is
    // 100 m from side to side everywhere, on an apron and off it (the player's choice; ICAO: 102 m off it)
    static const float onApron[6] = {15, 20, 25, 35, 40, 50};    // ICAO 12, 16.5, 22.5, 33.5, 40, 47.5
    static const float offApron[6] = {20, 20, 30, 40, 45, 50};   // ICAO 15.5, 20, 26, 37, 43.5, 51
    int i = code < 'A' ? 0 : code > 'F' ? 5 : code - 'A';
    return apron ? onApron[i] : offApron[i];
}

char codeForTaxiWidth(float w) {
    // the paved width each code needs (the same table as taxiWidthNeed in sim_market.cpp)
    static const float need[6] = {7.5f, 10.5f, 15.0f, 18.0f, 23.0f, 23.0f};
    char c = 0;
    for (int i = 0; i < 6; i++) if (w + 0.01f >= need[i]) c = (char)('A' + i);
    return c;
}

// The biggest stand whose shortest way to a runway runs over the path: the taxi paths are joined at
// their ends into a network, the shortest ways from all runways to every stand form a tree, and the
// stands below the path in that tree are the ones whose aircraft taxi on it. 0 = no stand does.
char pathTrafficCode(const Airport& ap, int pathId) {
    struct Node { Vec2 p; bool runway = false; int stand = -1; };
    std::vector<Node> nodes;
    auto nodeAt = [&](Vec2 p) {
        for (size_t i = 0; i < nodes.size(); i++) if (dist(nodes[i].p, p) < 1.0f) return (int)i;
        nodes.push_back({p});
        return (int)nodes.size() - 1;
    };
    struct Edge { int a, b; float len; int id; };
    std::vector<Edge> edges;
    for (auto& tp : ap.paths) {
        if (tp.pts.size() < 2) continue;
        int a = nodeAt(tp.pts.front()), b = nodeAt(tp.pts.back());
        for (auto [n, an] : {std::pair<int, const Anchor*>{a, &tp.start}, {b, &tp.end}}) {
            if (an->type == AnchorType::RunwayCL) nodes[n].runway = true;
            if (an->type == AnchorType::StandEntry) nodes[n].stand = an->ref;
        }
        edges.push_back({a, b, std::max(0.1f, tp.length()), tp.id});
    }
    size_t n = nodes.size();
    std::vector<std::vector<int>> adj(n);
    for (size_t e = 0; e < edges.size(); e++) {
        adj[edges[e].a].push_back((int)e);
        adj[edges[e].b].push_back((int)e);
    }
    std::vector<float> d(n, 1e18f);
    std::vector<int> via(n, -1);   // the edge it is reached over
    std::vector<char> done(n, 0);
    for (size_t i = 0; i < n; i++) if (nodes[i].runway) d[i] = 0;
    for (;;) {   // Dijkstra; the networks are small
        int u = -1;
        for (size_t i = 0; i < n; i++) if (!done[i] && d[i] < 1e17f && (u < 0 || d[i] < d[u])) u = (int)i;
        if (u < 0) break;
        done[u] = 1;
        if (nodes[u].stand >= 0 && !nodes[u].runway) continue;   // nothing taxies on through a stand
        for (int e : adj[u]) {
            int v = edges[e].a == u ? edges[e].b : edges[e].a;
            if (d[u] + edges[e].len < d[v]) { d[v] = d[u] + edges[e].len; via[v] = e; }
        }
    }
    char big = 0;
    for (size_t i = 0; i < n; i++) {
        if (nodes[i].stand < 0) continue;
        const Stand* s = ap.findStand(nodes[i].stand);
        if (!s) continue;
        for (int v = (int)i, guard = 0; via[v] >= 0 && guard < (int)n; guard++) {
            const Edge& e = edges[via[v]];
            if (e.id == pathId) { big = std::max(big, s->code); break; }
            v = e.a == v ? e.b : e.a;
        }
    }
    return big;
}

char pathWingCode(const Airport& ap, float width, char* biggestStand, int pathId, int standA, int standB) {
    char w = codeForTaxiWidth(width), big = 0;
    if (pathId >= 0) big = pathTrafficCode(ap, pathId);
    for (int sid : {standA, standB})   // a path being drawn to a stand: at least that stand's aircraft
        if (const Stand* s = sid >= 0 ? ap.findStand(sid) : nullptr) big = std::max(big, s->code);
    if (!big)
        for (auto& s : ap.stands) big = std::max(big, s.code);   // not used yet: anything might come
    if (biggestStand) *biggestStand = big;
    if (!w) return 0;
    return big ? std::min(w, big) : w;   // nothing bigger than the stands it leads to taxies here
}

char wingCodeFor(float clear, bool apron) {
    char c = 0;
    for (char k = 'A'; k <= 'F'; k++) if (clear + 0.01f >= wingClearNeed(k, apron)) c = k;
    return c;
}

namespace {
// The nearest point of a polygon (its outline, or 0 when the segment runs inside it) to segment ab.
float segPolyDist(Vec2 a, Vec2 b, const std::vector<Vec2>& poly, Vec2& p, Vec2& q) {
    size_t n = poly.size();
    if (n < 3) return 1e9f;
    if (pointInPoly(a, poly)) { p = q = a; return 0; }
    if (pointInPoly(b, poly)) { p = q = b; return 0; }
    float best = 1e9f;
    for (size_t i = 0; i < n; i++) {
        Vec2 pp, qq;
        float d = segSegDist(a, b, poly[i], poly[(i + 1) % n], &pp, &qq);
        if (d < best) { best = d; p = pp; q = qq; }
    }
    return best;
}
}  // namespace

WingClear wingClearance(const Airport& ap, const std::vector<Vec2>& pts, int startStand, int endStand) {
    WingClear out;
    size_t ns = pts.size() < 2 ? 0 : pts.size() - 1;
    for (size_t i = 0; i < ns; i++) {
        Vec2 a = pts[i], b = pts[i + 1];
        if (dist(a, b) < 0.5f) continue;
        Vec2 mid = (a + b) * 0.5f;
        bool apron = false;
        for (auto& ar : ap.aprons) if (pointInPoly(mid, ar.pts)) { apron = true; break; }
        // the stretch into a stand runs between its neighbours: the stand sizes keep their wings apart
        bool intoStand = (i == 0 && startStand >= 0) || (i + 1 == ns && endStand >= 0);
        float d = 1e9f;
        Vec2 from = a, at = a;
        std::string what;
        auto test = [&](const std::vector<Vec2>& poly, const std::string& name) {
            Vec2 p, q;
            float k = segPolyDist(a, b, poly, p, q);
            if (k < d && k < 100) { d = k; from = p; at = q; what = name; }   // (no code needs more than 51 m)
        };
        for (auto& t : ap.terminals) {
            test(t.pts, "TERMINAL " + t.name);
            for (auto& f : t.floors) if (f.outline.size() >= 3) test(f.outline, "TERMINAL " + t.name + " " + f.label);
        }
        for (auto& t : ap.towers) test(t.pts, "TOWER " + t.name);
        for (auto& v : ap.vparks) test(v.pts, std::string(isDepot(v.kind) ? "FUEL DEPOT " : "VEHICLE PARK ") + v.name);
        if (!intoStand)
            for (auto& s : ap.stands) {
                if (s.id == startStand || s.id == endStand) continue;
                Vec2 k[4];
                s.corners(k);
                test(std::vector<Vec2>(k, k + 4), "STAND " + s.name);
            }
        char code = wingCodeFor(d, apron);
        // the narrowest stretch: the one that lets the smallest code through, of those the closest
        if (d >= 1e8f) continue;   // nothing anywhere near
        if (code < out.code || (code == out.code && d < out.d)) {
            out.d = d;
            out.apron = apron;
            out.code = code;
            out.from = from;
            out.at = at;
            out.what = what;
        }
    }
    return out;
}

// ---------------------------------------------------------------- the landing roll

LandingRoll landingRoll(float vapp, float runwayLen) {
    LandingRoll r;
    const float kt = 0.5144f;
    bool catCD = vapp / kt > 120.5f;   // approach categories: A under 91 kt, B 91-120, C 121-140, D 141-165
    r.td = std::min(catCD ? 450.0f : 250.0f, 0.3f * runwayLen);
    r.aim = 0.6f * r.td;               // the glide path aims here; the flare floats it on to td
    r.vtd = vapp - 5 * kt;
    r.vba = vapp - 15 * kt;
    r.trans = 10 * (r.vtd + r.vba) * 0.5f;
    return r;
}

float landingExitDist(float vapp, float runwayLen, float decel, float vex, float acLength) {
    LandingRoll r = landingRoll(vapp, runwayLen);
    float brake = std::max(0.0f, r.vba * r.vba - vex * vex) / (2 * std::max(0.1f, decel));
    return r.td + r.trans + brake + 0.25f * acLength + 20;
}

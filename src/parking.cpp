// parking.cpp - the vehicle park as what it is: a car park. Rows of bays fill the whole area, drive-in
// aisles lie between them, and wherever the park touches an apron or a service road the vehicles drive
// in and out: the rows along such an edge leave straight onto it, the others through their aisle.
// The layout is worked out from the outline and from what lies around it, and kept until that changes.
#include "airport.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>

namespace {

const float kHalf = kBayWidth * 0.5f;
const float kLane = 7.0f;       // a lane across the rows, from aisle to aisle
const float kBlock = 104.0f;     // the longest row without one

unsigned mix(unsigned h, float v) {
    unsigned u;
    std::memcpy(&u, &v, 4);
    return h ^ (u + 0x9e3779b9u + (h << 6) + (h >> 2));
}

struct Box { Vec2 mn, mx; };
Box boxOf(const std::vector<Vec2>& p, float grow) {
    Box b{p[0], p[0]};
    for (auto& q : p) { b.mn.x = std::min(b.mn.x, q.x); b.mn.y = std::min(b.mn.y, q.y); b.mx.x = std::max(b.mx.x, q.x); b.mx.y = std::max(b.mx.y, q.y); }
    b.mn.x -= grow; b.mn.y -= grow; b.mx.x += grow; b.mx.y += grow;
    return b;
}
bool meets(const Box& a, const Box& b) { return a.mn.x <= b.mx.x && a.mx.x >= b.mn.x && a.mn.y <= b.mx.y && a.mx.y >= b.mn.y; }

// What lies around the park: may a vehicle drive there?
struct Around {
    std::vector<const PolyArea*> aprons, terms;
    std::vector<const TaxiPath*> roads;
    std::vector<const Stand*> stands;
    std::vector<const Runway*> runways;
    bool open(Vec2 q) const {
        bool ok = false, road = false;
        for (auto* r : roads)
            for (size_t i = 0; i + 1 < r->pts.size() && !road; i++) if (distPointSeg(q, r->pts[i], r->pts[i + 1]) <= r->width * 0.5f + 0.8f) road = true;
        for (auto* a : aprons) if (!ok && !road && pointInPoly(q, a->pts)) ok = true;
        if (!ok && !road) return false;
        for (auto* t : terms) if (pointInPoly(q, t->pts)) return false;
        if (!road) for (auto* r : runways) if (distPointSeg(q, r->a, r->b) <= r->width * 0.5f + 8.0f) return false;
        for (auto* s : stands) {
            Vec2 d = q - s->pos;
            if (std::fabs(dot(d, s->nose())) <= s->length * 0.5f + 1.5f && std::fabs(dot(d, s->side())) <= s->width * 0.5f + 1.5f) return false;
        }
        return true;
    }
};

struct Row { float v0, depth; int dir; };          // dir: -1 = noses towards smaller v, +1 = towards larger v
struct RowPlan { std::vector<Row> rows; float est = 0; bool aisle = false; };

// Every sensible way to fill a depth of H metres with rows and aisles: rows along either edge may nose
// outwards, inside every row faces an aisle. The last k rows are short ones (for stair trucks and tugs).
void rowPlans(float H, float deep, float flat, std::vector<RowPlan>& out) {
    for (int half = 0; half < 3; half++)
        for (int ends = 0; ends < 4; ends++) {
            std::string pre, post;
            if (ends & 1) pre += "d";
            if (half == 1) pre += "Ad";
            if (half == 2) post += "uA";
            if (ends & 2) post += "u";
            for (int n = 0; n < 24; n++) {
                std::string t = pre;
                for (int i = 0; i < n; i++) t += "uAd";
                t += post;
                int R = 0, A = 0;
                for (char c : t) (c == 'A' ? A : R)++;
                if (!R) continue;
                if (A * kBayAisle + R * flat > H) break;
                for (int k = 0; k <= R; k++) {
                    float h = A * kBayAisle + (R - k) * deep + k * flat;
                    if (h > H + 0.01f || (k == R && flat >= deep)) continue;
                    // what is left over makes the aisles wider; without an aisle it lies before the last row that noses out
                    float rest = H - h, wider = A ? rest / A : 0;
                    RowPlan p;
                    p.aisle = A > 0;
                    float v = 0;
                    int r = 0;
                    for (size_t i = 0; i < t.size(); i++) {
                        if (t[i] == 'A') { v += kBayAisle + wider; continue; }
                        float d = r < R - k ? deep : flat;
                        if (!A && i + 1 == t.size() && (ends & 2)) v += rest;
                        p.rows.push_back({v, d, t[i] == 'd' ? -1 : 1});
                        v += d;
                        r++;
                    }
                    int L = R - k;
                    p.est = L + 0.9f * std::min(k, L) + 0.3f * std::max(0, k - L);
                    out.push_back(p);
                }
            }
        }
    std::stable_sort(out.begin(), out.end(), [](const RowPlan& a, const RowPlan& b) { return a.est > b.est; });
}

struct Edge { Vec2 a, b, out; bool exit = false; };

float worth(const std::vector<ParkBay>& b, float deep) {
    int L = 0, S = 0;
    for (auto& x : b) (x.depth >= deep - 0.01f ? L : S)++;
    return L + 0.9f * std::min(S, L) + 0.3f * std::max(0, S - L);
}

// The park as a grid of cells between the bays: which of them hang together, and how far each is from a way out.
struct Ground {
    float cell = 2;
    Vec2 org;
    int w = 0, h = 0;
    std::vector<int> part;      // -1 = a bay or outside, else the piece it belongs to
    int at(Vec2 p) const {
        int x = (int)std::floor((p.x - org.x) / cell), y = (int)std::floor((p.y - org.y) / cell);
        return x >= 0 && y >= 0 && x < w && y < h ? y * w + x : -1;
    }
    Vec2 mid(int c) const { return {org.x + (c % w + 0.5f) * cell, org.y + (c / w + 0.5f) * cell}; }
};

}  // namespace

const ParkLayout& parkLayout(const Airport& ap, const PolyArea& vp) {
    struct Kept { unsigned hash = 0; ParkLayout l; };
    static std::map<int, Kept> kept;
    // what the layout depends on: the outline, and what lies next to it
    unsigned hash = mix(17, (float)vp.kind);
    for (auto& p : vp.pts) { hash = mix(hash, p.x); hash = mix(hash, p.y); }
    Around ar;
    if (vp.pts.size() >= 3) {
        const Box me = boxOf(vp.pts, 20);
        auto add = [&](const std::vector<Vec2>& pts, float extra) {
            if (pts.empty() || !meets(me, boxOf(pts, extra))) return false;
            for (auto& p : pts) { hash = mix(hash, p.x); hash = mix(hash, p.y); }
            hash = mix(hash, extra + 1000.0f * (float)pts.size());
            return true;
        };
        for (auto& a : ap.aprons) if (a.pts.size() >= 3 && add(a.pts, 0)) ar.aprons.push_back(&a);
        for (auto& r : ap.roads) if (add(r.pts, r.width)) ar.roads.push_back(&r);
        for (auto& t : ap.terminals) if (t.pts.size() >= 3 && add(t.pts, 0.5f)) ar.terms.push_back(&t);
        for (auto& r : ap.runways) if (add({r.a, r.b}, r.width + 10)) ar.runways.push_back(&r);
        for (auto& s : ap.stands) {
            Vec2 c[4];
            s.corners(c);
            if (add({c[0], c[1], c[2], c[3]}, 2)) ar.stands.push_back(&s);
        }
    }
    if (kept.size() > 64) kept.clear();
    Kept& k = kept[vp.id];
    if (k.hash == hash) return k.l;
    k.hash = hash;
    ParkLayout& out = k.l;
    out = ParkLayout();
    const std::vector<Vec2>& P = vp.pts;
    if (P.size() < 3 || isDepot(vp.kind)) return out;

    // ---- the edges where vehicles can drive out
    const bool ccw = polyArea(P) > 0;
    std::vector<Edge> edges;
    int exits = 0;
    for (size_t i = 0; i < P.size(); i++) {
        Edge e;
        e.a = P[i];
        e.b = P[(i + 1) % P.size()];
        float L = dist(e.a, e.b);
        if (L < 0.5f) continue;
        e.out = perp(normalize(e.b - e.a)) * (ccw ? -1.0f : 1.0f);
        float run = 0;
        for (float u = 1.5f; u < L; u += 1.5f) {
            run = ar.open(lerp(e.a, e.b, u / L) + e.out * 2.5f) ? run + 1.5f : 0;
            if (run >= 4.5f) e.exit = true;
        }
        if (e.exit) { exits++; out.exits.push_back({e.a, e.b}); }
        edges.push_back(e);
    }

    // ---- the directions the rows may run in: along the longest edges (and across them)
    std::vector<Vec2> axes;
    std::vector<Edge> byLen = edges;
    std::sort(byLen.begin(), byLen.end(), [](const Edge& a, const Edge& b) { return dist(a.a, a.b) > dist(b.a, b.b); });
    for (auto& e : byLen) {
        if (axes.size() >= 4) break;
        Vec2 d = normalize(e.b - e.a);
        bool have = false;
        for (auto& x : axes) if (std::fabs(cross(x, d)) < 0.05f) have = true;
        if (have) continue;
        axes.push_back(d);
        bool across = false;
        for (auto& x : axes) if (std::fabs(dot(x, d)) < 0.05f) across = true;
        if (!across) axes.push_back(perp(d));
    }

    const float area = std::fabs(polyArea(P));
    const Box bb = boxOf(P, 0);
    float bestScore = -1;
    for (float deep : {16.0f, 13.0f, 10.0f, 6.5f}) {
        const float flat = std::min(9.0f, deep);
        for (Vec2 ax : axes) {
            Vec2 ay = perp(ax);
            float u0 = 1e9f, u1 = -1e9f, v0 = 1e9f, v1 = -1e9f;
            for (auto& p : P) { u0 = std::min(u0, dot(p, ax)); u1 = std::max(u1, dot(p, ax)); v0 = std::min(v0, dot(p, ay)); v1 = std::max(v1, dot(p, ay)); }
            std::vector<RowPlan> plans;
            rowPlans(v1 - v0 - 0.6f, deep, flat, plans);
            for (size_t pi = 0; pi < plans.size() && pi < 18; pi++) {
                const RowPlan& plan = plans[pi];
                for (int lanes = 0; lanes < (plan.aisle ? 4 : 1); lanes++) {
                    // ---- the bays
                    std::vector<ParkBay> bays;
                    const float ua = u0 + 0.3f + (lanes & 1 ? kLane : 0), ub = u1 - 0.3f - (lanes & 2 ? kLane : 0);
                    if (ub - ua < kBayWidth) continue;
                    const int blocks = plan.aisle ? std::max(1, (int)std::ceil((ub - ua) / kBlock)) : 1;
                    const float bl = (ub - ua - (blocks - 1) * kLane) / blocks;
                    for (auto& r : plan.rows) {
                        Vec2 nose = ay * (float)r.dir;
                        float vm = v0 + 0.3f + r.v0 + r.depth * 0.5f;
                        for (int b = 0; b < blocks; b++) {
                            int n = (int)std::floor(bl / kBayWidth + 0.001f);
                            float at = ua + b * (bl + kLane) + (bl - n * kBayWidth) * 0.5f;
                            for (int i = 0; i < n; i++) {
                                Vec2 c = ax * (at + (i + 0.5f) * kBayWidth) + ay * vm;
                                Vec2 hh = ay * (r.depth * 0.5f), ww = ax * (kHalf * 0.85f);
                                if (!pointInPoly(c + hh + ww, P) || !pointInPoly(c + hh - ww, P) || !pointInPoly(c - hh + ww, P) || !pointInPoly(c - hh - ww, P)) continue;
                                bool clear = true;   // the room in front of it, to drive out and turn
                                for (float t : {2.5f, 6.0f, 9.5f, 13.5f})
                                    for (float s : {-1.0f, 1.0f}) {
                                        Vec2 q = c + nose * (r.depth * 0.5f + t) + ax * (s * 1.6f);
                                        if (clear && !pointInPoly(q, P) && !ar.open(q)) clear = false;
                                    }
                                if (!clear) continue;
                                ParkBay y;
                                y.pos = c;
                                y.rot = std::atan2(nose.y, nose.x);
                                y.depth = r.depth;
                                bays.push_back(y);
                            }
                        }
                    }
                    if (bays.empty() || worth(bays, deep) <= bestScore) continue;
                    // ---- the ground between them: which pieces hang together, which edges each can leave by
                    Ground g;
                    g.cell = area > 12000 ? 3.0f : 2.0f;
                    g.org = bb.mn;
                    g.w = (int)std::ceil((bb.mx.x - bb.mn.x) / g.cell) + 1;
                    g.h = (int)std::ceil((bb.mx.y - bb.mn.y) / g.cell) + 1;
                    if ((long long)g.w * g.h > 400000) continue;
                    g.part.assign((size_t)g.w * g.h, -2);
                    for (int c = 0; c < g.w * g.h; c++) if (!pointInPoly(g.mid(c), P)) g.part[c] = -1;
                    for (auto& b : bays) {
                        Vec2 n = {std::cos(b.rot), std::sin(b.rot)}, s = perp(n);
                        float R = b.depth * 0.5f + 4;
                        int x0 = std::max(0, (int)((b.pos.x - R - g.org.x) / g.cell)), x1 = std::min(g.w - 1, (int)((b.pos.x + R - g.org.x) / g.cell));
                        int y0 = std::max(0, (int)((b.pos.y - R - g.org.y) / g.cell)), y1 = std::min(g.h - 1, (int)((b.pos.y + R - g.org.y) / g.cell));
                        for (int y = y0; y <= y1; y++)
                            for (int x = x0; x <= x1; x++) {
                                Vec2 d = g.mid(y * g.w + x) - b.pos;
                                if (std::fabs(dot(d, n)) < b.depth * 0.5f + 1.2f && std::fabs(dot(d, s)) < kHalf + 1.2f) g.part[y * g.w + x] = -1;
                            }
                    }
                    int parts = 0;
                    std::vector<int> stack;
                    for (int c0 = 0; c0 < g.w * g.h; c0++) {
                        if (g.part[c0] != -2) continue;
                        g.part[c0] = parts;
                        stack.assign(1, c0);
                        while (!stack.empty()) {
                            int c = stack.back(), x = c % g.w, y = c / g.w;
                            stack.pop_back();
                            for (int d = 0; d < 4; d++) {
                                int nx = x + (d == 0) - (d == 1), ny = y + (d == 2) - (d == 3);
                                if (nx < 0 || ny < 0 || nx >= g.w || ny >= g.h || g.part[ny * g.w + nx] != -2) continue;
                                g.part[ny * g.w + nx] = parts;
                                stack.push_back(ny * g.w + nx);
                            }
                        }
                        parts++;
                    }
                    std::vector<int> leaves((size_t)parts, 0);      // per piece: the exit edges it reaches
                    for (auto& e : edges) {
                        if (!e.exit) continue;
                        std::vector<char> seen((size_t)parts, 0);
                        float L = dist(e.a, e.b);
                        for (float u = 1.5f; u < L; u += 1.5f) {
                            Vec2 q = lerp(e.a, e.b, u / L);
                            if (!ar.open(q + e.out * 2.5f)) continue;
                            for (float in : {1.2f, 2.6f}) {
                                int c = g.at(q - e.out * in);
                                if (c >= 0 && g.part[c] >= 0) seen[g.part[c]] = 1;
                            }
                        }
                        for (int p = 0; p < parts; p++) leaves[p] += seen[p];
                    }
                    double sum = 0;
                    int outward = 0;
                    std::vector<ParkBay> good;
                    for (auto& b : bays) {
                        Vec2 q = b.pos + Vec2{std::cos(b.rot), std::sin(b.rot)} * (b.depth * 0.5f + kBayOut);
                        if (!pointInPoly(q, P)) { good.push_back(b); sum += 1; outward++; continue; }   // it noses straight out
                        int c = g.at(q), part = c >= 0 ? g.part[c] : -1;
                        if (part < 0) continue;
                        if (!exits) { good.push_back(b); sum += 1; continue; }               // no way out at all (that is said elsewhere)
                        if (!leaves[part]) continue;
                        good.push_back(b);
                        sum += (double)leaves[part] / exits;
                    }
                    if (good.empty()) continue;
                    float score = worth(good, deep) * (0.55f + 0.45f * (float)(sum / good.size()) + 0.08f * (float)outward / good.size());
                    if (score <= bestScore + 0.01f) continue;
                    bestScore = score;
                    out.bays = good;
                }
            }
        }
        if (bestScore > 0) break;   // the deepest bays that fit at all
    }

    // ---- how far each bay is from a way out: those near one are taken first
    for (auto& b : out.bays) {
        Vec2 q = b.pos + Vec2{std::cos(b.rot), std::sin(b.rot)} * (b.depth * 0.5f + kBayOut);
        b.way = 0;
        if (!pointInPoly(q, P)) continue;
        float d = 1e9f;
        for (auto& e : edges) if (e.exit) d = std::min(d, distPointSeg(q, e.a, e.b));
        b.way = exits ? d : 0;
    }
    std::stable_sort(out.bays.begin(), out.bays.end(), [](const ParkBay& a, const ParkBay& b) { return a.way < b.way; });
    return out;
}

int parkBayCount(const Airport& ap, const PolyArea& vp) { return (int)parkLayout(ap, vp).bays.size(); }

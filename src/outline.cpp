// outline.cpp - upper floors of a terminal with an outline of their own (Floor::outline).
// An upper floor may reach out over the apron: vehicles, service roads and people pass under it. A
// parking area, a vehicle park, a taxi path, a runway or a tower cannot lie there. And the paved
// taxiway that is laid under a taxi path drawn over grass.
#include "airport.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

float edgeDistance(Vec2 p, const std::vector<Vec2>& poly) {
    float best = 1e9f;
    for (size_t i = 0; i < poly.size(); i++) best = std::min(best, distPointSeg(p, poly[i], poly[(i + 1) % poly.size()]));
    return best;
}

// Anti-clockwise, without points that are the same or lie on a straight edge.
std::vector<Vec2> clean(std::vector<Vec2> p) {
    for (bool again = true; again && p.size() > 2;) {
        again = false;
        for (size_t i = 0; i < p.size(); i++) {
            Vec2 a = p[(i + p.size() - 1) % p.size()], b = p[i], c = p[(i + 1) % p.size()];
            if (dist(a, b) > 0.02f && distPointSeg(b, a, c) > 0.02f) continue;
            p.erase(p.begin() + (long)i);
            again = true;
            break;
        }
    }
    if (polyArea(p) < 0) std::reverse(p.begin(), p.end());
    return p;
}

// Points along the edges of a polygon, its corners included, at most `step` apart.
template <class Fn> void walkEdges(const std::vector<Vec2>& poly, float step, Fn fn) {
    for (size_t i = 0; i < poly.size(); i++) {
        Vec2 a = poly[i], b = poly[(i + 1) % poly.size()];
        int n = std::max(1, (int)std::ceil(dist(a, b) / step));
        for (int k = 0; k < n; k++) fn(lerp(a, b, (float)k / (float)n));
    }
}

// Do two areas share ground (more than a strip of half a metre along their edges)?
bool areasOverlap(const std::vector<Vec2>& a, const std::vector<Vec2>& b) {
    if (a.size() < 3 || b.size() < 3) return false;
    bool hit = false;
    auto deep = [&](Vec2 p, const std::vector<Vec2>& poly) { if (!hit && pointInPoly(p, poly) && edgeDistance(p, poly) > 0.5f) hit = true; };
    walkEdges(a, 2.0f, [&](Vec2 p) { deep(p, b); });
    walkEdges(b, 2.0f, [&](Vec2 p) { deep(p, a); });
    deep(polyCentroid(a), b);   // the same shape twice: no edge of one is inside the other
    return hit;
}

// Does a strip (a line and the width to each side) touch an area?
bool stripTouches(const std::vector<Vec2>& line, float half, const std::vector<Vec2>& area) {
    for (size_t i = 0; i + 1 < line.size(); i++) {
        int n = std::max(1, (int)std::ceil(dist(line[i], line[i + 1]) / 2.0f));
        for (int k = 0; k <= n; k++) {
            Vec2 p = lerp(line[i], line[i + 1], (float)k / (float)n);
            if (pointInPoly(p, area) || edgeDistance(p, area) < half - 0.3f) return true;
        }
    }
    return false;
}

std::vector<Vec2> rectOf(const Vec2 c[4]) { return std::vector<Vec2>(c, c + 4); }

// Every floor that reaches out further than the ground floor: f(terminal, floor, outline).
template <class Fn> void eachUpperFloor(const Airport& ap, Fn fn) {
    for (auto& t : ap.terminals)
        for (size_t fi = 1; fi < t.floors.size(); fi++)
            if (t.floors[fi].outline.size() >= 3) fn(t, (int)fi, t.floors[fi].outline);
}

}  // namespace

// Joins b to a (add) or cuts it out of a. Both are simple polygons; edges may lie on one another.
// The result is the biggest piece; a hole that the two close in is filled. False = nothing changed
// (they do not touch, or all of b is in a already ...).
bool polyCombine(const std::vector<Vec2>& a0, const std::vector<Vec2>& b0, bool add, std::vector<Vec2>& out) {
    std::vector<Vec2> A = clean(a0), B = clean(b0);
    if (A.size() < 3 || B.size() < 3) return false;
    const float eps = 0.02f;
    std::vector<Vec2> node;
    auto nodeOf = [&](Vec2 p) {
        for (size_t i = 0; i < node.size(); i++) if (dist(node[i], p) < eps) return (int)i;
        node.push_back(p);
        return (int)node.size() - 1;
    };
    // the edges of p, cut wherever the other polygon crosses or touches them
    auto pieces = [&](const std::vector<Vec2>& p, const std::vector<Vec2>& q) {
        std::vector<std::pair<int, int>> o;
        for (size_t i = 0; i < p.size(); i++) {
            Vec2 s = p[i], e = p[(i + 1) % p.size()], d = e - s;
            float L = len(d);
            std::vector<float> cut = {0, 1};
            for (size_t j = 0; j < q.size(); j++) {
                Vec2 u = q[j], v = q[(j + 1) % q.size()], w = v - u;
                float t = 0;
                if (distPointSeg(u, s, e, &t) < eps) cut.push_back(t);
                float den = cross(d, w);
                if (std::fabs(den) < 1e-6f * L * len(w)) continue;
                float tt = cross(u - s, w) / den, uu = cross(u - s, d) / den;
                if (tt > 0 && tt < 1 && uu >= -1e-4f && uu <= 1.0001f) cut.push_back(tt);
            }
            std::sort(cut.begin(), cut.end());
            for (size_t k = 0; k + 1 < cut.size(); k++) {
                int na = nodeOf(lerp(s, e, cut[k])), nb = nodeOf(lerp(s, e, cut[k + 1]));
                if (na != nb) o.push_back({na, nb});
            }
        }
        return o;
    };
    std::vector<std::pair<int, int>> pa = pieces(A, B), pb = pieces(B, A);
    // 1 inside, -1 outside, 2 along an edge of the other in the same direction, 3 the other way round
    auto where = [&](std::pair<int, int> e, const std::vector<Vec2>& q) {
        Vec2 m = (node[e.first] + node[e.second]) * 0.5f, d = node[e.second] - node[e.first];
        for (size_t j = 0; j < q.size(); j++) {
            Vec2 u = q[j], v = q[(j + 1) % q.size()];
            if (distPointSeg(m, u, v) < eps && std::fabs(cross(normalize(d), normalize(v - u))) < 0.05f) return dot(d, v - u) > 0 ? 2 : 3;
        }
        return pointInPoly(m, q) ? 1 : -1;
    };
    std::vector<std::pair<int, int>> keep;
    for (auto& e : pa) { int w = where(e, B); if (w == -1 || w == (add ? 2 : 3)) keep.push_back(e); }
    for (auto& e : pb) {
        int w = where(e, A);
        if (add && w == -1) keep.push_back(e);
        if (!add && w == 1) keep.push_back({e.second, e.first});
    }
    // closed rings out of the pieces; the biggest one is the floor
    std::vector<char> used(keep.size(), 0);
    std::vector<Vec2> best;
    float bestA = 0;
    for (size_t k0 = 0; k0 < keep.size(); k0++) {
        if (used[k0]) continue;
        std::vector<Vec2> ring;
        int start = keep[k0].first, at = keep[k0].second;
        Vec2 dir = node[at] - node[start];
        used[k0] = 1;
        ring.push_back(node[start]);
        for (size_t guard = 0; at != start && guard < keep.size() + 1; guard++) {
            ring.push_back(node[at]);
            int nx = -1;
            float turn = 1e9f;   // where several go on: the sharpest to the right, so that rings that touch stay apart
            for (size_t k = 0; k < keep.size(); k++) {
                if (used[k] || keep[k].first != at) continue;
                Vec2 d = node[keep[k].second] - node[at];
                float a = std::atan2(cross(dir, d), dot(dir, d));
                if (a < turn) { turn = a; nx = (int)k; }
            }
            if (nx < 0) { ring.clear(); break; }
            used[nx] = 1;
            dir = node[keep[nx].second] - node[at];
            at = keep[nx].second;
        }
        if (ring.size() < 3) continue;
        float ar = polyArea(ring);
        if (ar > bestA) { bestA = ar; best = ring; }
    }
    best = clean(best);
    if (best.size() < 3) return false;
    float was = std::fabs(polyArea(A)), now = std::fabs(polyArea(best));
    if (add) {
        if (now < was + 0.5f) return false;
        for (auto& p : A) if (!insideOrOn(p, best, 0.1f)) return false;   // two separate pieces: the bigger one was not ours
    } else if (now > was - 0.5f) return false;
    out = best;
    return true;
}

std::string underUpperFloor(const Airport& ap, const std::vector<Vec2>& area) {
    std::string s;
    eachUpperFloor(ap, [&](const PolyArea& t, int fi, const std::vector<Vec2>& o) { if (s.empty() && areasOverlap(area, o)) s = t.name + " " + floorTitle(t, fi); });
    return s;
}

std::string underUpperFloor(const Airport& ap, const std::vector<Vec2>& line, float width) {
    std::string s;
    eachUpperFloor(ap, [&](const PolyArea& t, int fi, const std::vector<Vec2>& o) { if (s.empty() && stripTouches(line, width * 0.5f, o)) s = t.name + " " + floorTitle(t, fi); });
    return s;
}

// What would lie under an upper floor with this outline and cannot: "STAND A3", "TAXI PATH TP4" ...
static std::string whatLiesUnder(const Airport& ap, const PolyArea& t, const std::vector<Vec2>& o) {
    Vec2 c[4];
    for (auto& s : ap.stands) { s.corners(c); if (areasOverlap(rectOf(c), o)) return "STAND " + s.name; }
    for (auto& p : ap.paths) if (stripTouches(p.pts, p.width * 0.5f, o)) return "TAXI PATH " + p.name;
    for (auto& v : ap.vparks) if (areasOverlap(v.pts, o)) return std::string(isDepot(v.kind) ? "FUEL DEPOT " : "VEHICLE PARK ") + v.name;
    for (auto& r : ap.runways) { r.corners(c); if (areasOverlap(rectOf(c), o)) return "RUNWAY " + r.name; }
    for (auto& w : ap.towers) if (areasOverlap(w.pts, o)) return "TOWER " + w.name;
    for (auto& x : ap.terminals) if (x.id != t.id && areasOverlap(x.pts, o)) return "TERMINAL " + x.name;
    return "";
}

static std::string tooLow(float h) {
    char b[160];
    snprintf(b, sizeof b, " REACHES OUT OVER THE APRON %.1f M UP: A BUS NEEDS %.1f M. DO THIS: MAKE THE GROUND FLOOR HIGHER", h, kOverhangClear);
    return b;
}

std::vector<std::string> overhangProblems(const Airport& ap) {
    std::vector<std::string> out;
    eachUpperFloor(ap, [&](const PolyArea& t, int fi, const std::vector<Vec2>& o) {
        std::string w = whatLiesUnder(ap, t, o), me = t.name + " " + floorTitle(t, fi);
        if (!w.empty()) out.push_back(w + " LIES UNDER " + me + ". DO THIS: MOVE IT OUT FROM UNDER THE FLOOR, OR DRAW THE FLOOR SMALLER");
        else if (hasOverhang(t, fi) && t.floors[0].height < kOverhangClear)
            out.push_back(me + tooLow(t.floors[0].height));
    });
    return out;
}

bool hasOverhang(const PolyArea& t, int fi) {
    if (fi < 1 || fi >= (int)t.floors.size() || t.floors[fi].outline.size() < 3) return false;
    bool out = false;
    walkEdges(t.floors[fi].outline, 2.0f, [&](Vec2 p) { if (!out && !insideOrOn(p, t.pts, 0.6f)) out = true; });
    return out;
}

// Gives an upper floor an outline of its own (empty = the ground floor's again). Its gates and doors
// move with the wall they stand in, gate desks with their gate. Returns why it cannot be, "" = done.
std::string setFloorOutline(Airport& ap, PolyArea& t, int fi, std::vector<Vec2> o) {
    if (fi < 1 || fi >= (int)t.floors.size()) return "THE GROUND FLOOR HAS THE OUTLINE OF THE TERMINAL: CHANGE IT ON THE AIRPORT MAP";
    if (!o.empty()) {
        o = clean(o);
        if (o.size() < 3 || std::fabs(polyArea(o)) < 50) return "THE FLOOR WOULD BE TOO SMALL";
        if (!areasOverlap(o, t.pts)) return "THE FLOOR MUST REST ON THE TERMINAL: PART OF IT HAS TO LIE OVER THE GROUND FLOOR";
        std::string w = whatLiesUnder(ap, t, o);
        if (!w.empty()) return w + " WOULD LIE UNDER THE FLOOR: THERE CAN BE AN APRON AND SERVICE ROADS UNDER IT, NO PARKING AREA, VEHICLE PARK OR TAXI PATH";
    }
    Floor& f = t.floors[fi];
    const std::vector<Vec2> now = o.empty() ? t.pts : o;
    struct Move { int id; Vec2 at, d; float rot; };
    std::vector<Move> moves;
    for (auto& it : f.items) {
        if (!itemOnWall(it.type)) continue;
        Vec2 on, out;
        if (!nearestWall(t, it.pos, on, out, fi) || dist(on, it.pos) > 1.0f) continue;
        if (edgeDistance(on, now) < 0.3f) continue;   // its wall is still there
        // straight out (or in) to the wall there is now
        float best = 1e9f;
        for (size_t i = 0; i < now.size(); i++) {
            Vec2 a = now[i], e = now[(i + 1) % now.size()] - a;
            float den = cross(out, e);
            if (std::fabs(den) < 1e-5f) continue;
            float s = cross(a - on, e) / den, u = cross(a - on, out) / den;
            if (u >= 0 && u <= 1 && std::fabs(s) < std::fabs(best)) best = s;
        }
        if (std::fabs(best) > 200) continue;
        moves.push_back({it.id, it.pos, out * best, it.rot});
    }
    f.outline = std::move(o);
    for (auto& m : moves)
        for (auto& it : f.items) {
            if (it.id == m.id) it.pos = m.at + m.d;
            else if (it.type == ItemType::GateDesk && dist(it.pos, m.at) < 12.0f) it.pos += m.d;
        }
    for (auto& it : f.items)   // square to the wall they are in now
        if (itemOnWall(it.type)) {
            Vec2 on, out;
            if (nearestWall(t, it.pos, on, out, fi) && dist(on, it.pos) < 1.0f) { it.pos = on; it.rot = std::atan2(out.y, out.x); }
        }
    return "";
}

float floorArea(const PolyArea& t, int fi) { return std::fabs(polyArea(floorPts(t, fi))); }

// Columns hold up what reaches out: along its outer edges, never on a service road.
std::vector<Vec2> overhangColumns(const Airport& ap, const PolyArea& t) {
    std::vector<Vec2> out;
    for (size_t fi = 1; fi < t.floors.size(); fi++) {
        const std::vector<Vec2>& o = t.floors[fi].outline;
        if (o.size() < 3) continue;
        float sg = polyArea(o) > 0 ? 1.0f : -1.0f;
        for (size_t i = 0; i < o.size(); i++) {
            Vec2 a = o[i], b = o[(i + 1) % o.size()];
            float L = dist(a, b);
            if (L < 4) continue;
            Vec2 e = (b - a) / L, in = perp(e) * sg;
            int n = std::max(1, (int)std::lround((L - 2) / 15.0f));
            for (int k = 0; k <= n; k++) {
                Vec2 p = a + e * (1.0f + (L - 2) * (float)k / (float)n) + in;
                if (insideOrOn(p, t.pts, 2.0f)) continue;
                bool bad = false;
                for (auto& c : out) if (dist(c, p) < 4) bad = true;
                for (auto& r : ap.roads)
                    for (size_t s = 0; s + 1 < r.pts.size() && !bad; s++) if (distPointSeg(p, r.pts[s], r.pts[s + 1]) < r.width * 0.5f + 1.0f) bad = true;
                if (!bad) out.push_back(p);
            }
        }
    }
    return out;
}

// ---------------------------------------------------------------- the pavement under a taxi path

// The stretches of the line that run over grass: where the middle or one of the wheel tracks is not on
// an apron, a taxiway or a runway.
static std::vector<std::vector<Vec2>> grassRuns(const Airport& ap, const std::vector<Vec2>& pts, float width) {
    auto paved = [&](Vec2 p) {
        for (auto& a : ap.aprons) if (insideOrOn(p, a.pts, 0.1f)) return true;
        for (auto& a : ap.taxiways) if (insideOrOn(p, a.pts, 0.1f)) return true;
        for (auto& r : ap.runways) if (distPointSeg(p, r.a, r.b) <= r.width * 0.5f + 0.1f) return true;
        return false;
    };
    auto grass = [&](Vec2 p, Vec2 n) { return !paved(p) || !paved(p + n * (width * 0.45f)) || !paved(p - n * (width * 0.45f)); };
    std::vector<std::vector<Vec2>> runs;
    std::vector<Vec2> cur;
    auto close = [&]() {
        float L = 0;
        for (size_t i = 0; i + 1 < cur.size(); i++) L += dist(cur[i], cur[i + 1]);
        if (L >= 4) runs.push_back(cur);
        cur.clear();
    };
    for (size_t i = 0; i + 1 < pts.size(); i++) {
        Vec2 a = pts[i], b = pts[i + 1];
        float L = dist(a, b);
        if (L < 0.5f) continue;
        Vec2 e = (b - a) / L, n = perp(e);
        int k = std::max(1, (int)std::ceil(L / 2.0f));
        for (int j = 0; j < k; j++) {
            float s0 = L * (float)j / (float)k, s1 = L * (float)(j + 1) / (float)k;
            if (grass(a + e * ((s0 + s1) * 0.5f), n)) {
                if (cur.empty()) cur.push_back(a + e * s0);
                if (cur.size() >= 2 && std::fabs(cross(normalize(cur.back() - cur[cur.size() - 2]), e)) < 1e-3f) cur.back() = a + e * s1;
                else cur.push_back(a + e * s1);
            } else close();
        }
    }
    close();
    return runs;
}

bool pathOnGrass(const Airport& ap, const std::vector<Vec2>& pts, float width) { return !grassRuns(ap, pts, width).empty(); }

int linkStands(Airport& ap, std::vector<std::string>* left) {
    int n = 0;
    for (size_t si = 0; si < ap.stands.size(); si++) {
        const Stand s = ap.stands[si];
        Vec2 from = s.entrance(), back = s.nose() * -1.0f;
        bool has = false;
        for (auto& p : ap.paths) if (p.pts.size() >= 2 && (dist(p.pts.front(), from) < 2.5f || dist(p.pts.back(), from) < 2.5f)) has = true;
        if (has) continue;
        // straight back from the tail: the first taxi path in the way
        const Vec2 far = from + back * 160.0f;
        float best = 1e9f;
        Anchor end;
        Vec2 at;
        for (auto& p : ap.paths)
            for (size_t i = 0; i + 1 < p.pts.size(); i++) {
                Vec2 a = p.pts[i], e = p.pts[i + 1] - a;
                float den = cross(far - from, e);
                if (fabsf(den) < 1e-3f) continue;
                float u = cross(a - from, e) / den, v = cross(a - from, far - from) / den;
                if (u < 0 || u > 1 || v < -1e-4f || v > 1.0001f || u * 160 >= best || u * 160 < 1) continue;
                best = u * 160;
                at = a + e * v;
                end = Anchor{AnchorType::PathJoin, p.id, (int)i, std::max(0.0f, std::min(1.0f, v))};
            }
        bool blocked = best > 1e8f;
        auto crosses = [&](const std::vector<Vec2>& poly) {
            for (float d = 1; d < best && !blocked; d += 2) if (pointInPoly(from + back * d, poly)) blocked = true;
        };
        for (auto& o : ap.stands) {
            if (o.id == s.id || blocked) continue;
            Vec2 c[4];
            o.corners(c);
            crosses({c[0], c[1], c[2], c[3]});
        }
        for (auto* polys : {&ap.terminals, &ap.towers, &ap.vparks}) for (auto& p : *polys) crosses(p.pts);
        if (blocked) { if (left) left->push_back(s.name); continue; }
        TaxiPath p;
        p.id = ap.newId();
        for (int i = 1;; i++) if (!ap.nameUsed("TP" + std::to_string(i))) { p.name = "TP" + std::to_string(i); break; }
        p.pts = {from, at};
        p.width = std::max(15.0f, taxiWidthNeed(s.code));
        p.start = Anchor{AnchorType::StandEntry, s.id, 0, 0};
        p.end = end;
        ap.paths.push_back(p);
        ap.normalizeJoins();
        paveUnderPath(ap, {from, at}, p.width);
        n++;
    }
    if (n) ap.resolve();
    return n;
}

int paveUnderPath(Airport& ap, const std::vector<Vec2>& pts, float width, float* area) {
    if (area) *area = 0;
    const float half = width * 0.5f + 1.5f;   // a metre and a half of shoulder on each side of what the wheels need
    std::vector<std::vector<Vec2>> runs = grassRuns(ap, pts, width);
    int made = 0;
    for (auto& r : runs) {
        // a little into the pavement at both ends, so that no strip of grass is left between them
        Vec2 d0 = normalize(r[0] - r[1]), d1 = normalize(r.back() - r[r.size() - 2]);
        r.front() += d0 * 2.0f;
        r.back() += d1 * 2.0f;
        // both edges of the strip, mitred at the bends
        std::vector<Vec2> left, right;
        for (size_t i = 0; i < r.size(); i++) {
            Vec2 a = i > 0 ? normalize(r[i] - r[i - 1]) : normalize(r[1] - r[0]);
            Vec2 b = i + 1 < r.size() ? normalize(r[i + 1] - r[i]) : a;
            Vec2 na = perp(a), nb = perp(b), m = normalize(na + nb);
            float c = dot(m, na);
            if (c > 0.5f) { left.push_back(r[i] + m * (half / c)); right.push_back(r[i] - m * (half / c)); }
            else {   // a hairpin: a blunt corner on the outside
                left.push_back(r[i] + na * half); left.push_back(r[i] + nb * half);
                right.push_back(r[i] - na * half); right.push_back(r[i] - nb * half);
            }
        }
        PolyArea p;
        p.id = ap.newId();
        for (int i = 1;; i++) {
            p.name = "TWY" + std::to_string(i);
            bool used = false;
            for (auto& t : ap.taxiways) if (t.name == p.name) used = true;
            if (!used) break;
        }
        p.pts = left;
        p.pts.insert(p.pts.end(), right.rbegin(), right.rend());
        if (area) *area += std::fabs(polyArea(p.pts));
        ap.taxiways.push_back(p);
        made++;
    }
    return made;
}

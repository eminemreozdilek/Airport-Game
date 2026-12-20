// sim_drive.cpp - where ground vehicles may drive, and the way they take.
// They move freely on the aprons and in the vehicle parks; between those they keep to the service
// roads. They never cross a building or a runway, and never another stand than the one they work at
// (or come from). The area is a grid of 3 m cells; a way is the shortest one through it, pulled
// tight, around the vehicles that stand still in its way.
#include "sim.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <queue>

namespace {
const int DX[8] = {1, -1, 0, 0, 1, 1, -1, -1}, DY[8] = {0, 0, 1, -1, 1, -1, 1, -1};
}

static void markBays(DriveGrid& g, const Airport& ap);

void DriveGrid::build(const Airport& ap) {
    w = h = 0;
    flag.clear();
    stand.clear();
    bool any = false;
    Vec2 mn{0, 0}, mx{0, 0};
    auto grow = [&](Vec2 p, float r) {
        if (!any) { mn = mx = p; any = true; }
        mn.x = std::min(mn.x, p.x - r); mn.y = std::min(mn.y, p.y - r);
        mx.x = std::max(mx.x, p.x + r); mx.y = std::max(mx.y, p.y + r);
    };
    for (auto& a : ap.aprons) for (auto& p : a.pts) grow(p, 0);
    for (auto& a : ap.vparks) for (auto& p : a.pts) grow(p, 0);
    for (auto& r : ap.roads) for (auto& p : r.pts) grow(p, r.width);
    if (!any) return;
    org = {floorf(mn.x) - 2 * cell, floorf(mn.y) - 2 * cell};
    w = (int)ceilf((mx.x - org.x) / cell) + 3;
    h = (int)ceilf((mx.y - org.y) / cell) + 3;
    if ((long long)w * h > 4000000) { w = h = 0; return; }   // far too big: vehicles drive straight
    flag.assign((size_t)w * h, 0);
    stand.assign((size_t)w * h, -1);
    // they drive under an upper floor that reaches out over the apron, but not through its columns
    std::vector<Vec2> columns;
    for (auto& t : ap.terminals) for (Vec2 q : overhangColumns(ap, t)) columns.push_back(q);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int c = y * w + x;
            Vec2 p = centre(c);
            bool drive = false, road = false;
            // any part of the cell on an apron, a park or a road (its middle and four points near its corners):
            // areas drawn edge to edge, or a hand's breadth apart, are joined whatever the grid
            const float k = cell * 0.45f;
            const Vec2 sample[5] = {p, p + Vec2{k, k}, p + Vec2{-k, k}, p + Vec2{k, -k}, p + Vec2{-k, -k}};
            for (const Vec2& q : sample) {
                for (auto& a : ap.aprons) if (!drive && pointInPoly(q, a.pts)) drive = true;
                // a fuel depot: only the lane along its loading bay, the tanks stand in the rest
                for (auto& a : ap.vparks) if (!drive && pointInPoly(q, a.pts) && (!isDepot(a.kind) || depotLane(a.pts, q))) drive = true;
                for (auto& r : ap.roads)
                    for (size_t i = 0; i + 1 < r.pts.size() && !road; i++)
                        if (distPointSeg(q, r.pts[i], r.pts[i + 1]) <= r.width * 0.5f + 0.8f) road = true;
            }
            drive = drive || road;
            if (drive && !road)   // a runway is no place to drive (unless a service road crosses it)
                for (auto& rw : ap.runways) if (distPointSeg(p, rw.a, rw.b) <= rw.width * 0.5f + 8.0f) drive = false;
            if (drive)
                for (auto& t : ap.terminals) if (t.pts.size() >= 3 && pointInPoly(p, t.pts)) drive = false;
            if (drive && !road) for (Vec2 q : columns) if (dist(p, q) < cell * 0.7f) drive = false;
            if (drive) flag[c] = 1;
            for (size_t si = 0; si < ap.stands.size(); si++) {
                const Stand& s = ap.stands[si];
                Vec2 d = p - s.pos;
                if (fabsf(dot(d, s.nose())) <= s.length * 0.5f + 1.5f && fabsf(dot(d, s.side())) <= s.width * 0.5f + 1.5f) { stand[c] = (short)si; break; }
            }
        }
    markBays(*this, ap);
}

// The parking bays: nobody drives across them while there is an aisle (route() charges for it).
static void markBays(DriveGrid& g, const Airport& ap) {
    for (auto& v : ap.vparks) {
        if (isDepot(v.kind)) continue;
        for (auto& b : parkLayout(ap, v).bays) {
            Vec2 n = {cosf(b.rot), sinf(b.rot)}, s = perp(n);
            float R = b.depth * 0.5f + 3;
            int x0 = std::max(0, (int)((b.pos.x - R - g.org.x) / g.cell)), x1 = std::min(g.w - 1, (int)((b.pos.x + R - g.org.x) / g.cell));
            int y0 = std::max(0, (int)((b.pos.y - R - g.org.y) / g.cell)), y1 = std::min(g.h - 1, (int)((b.pos.y + R - g.org.y) / g.cell));
            for (int y = y0; y <= y1; y++)
                for (int x = x0; x <= x1; x++) {
                    Vec2 d = g.centre(y * g.w + x) - b.pos;
                    if (fabsf(dot(d, n)) < b.depth * 0.5f + 0.6f && fabsf(dot(d, s)) < kBayWidth * 0.5f + 0.6f) g.flag[y * g.w + x] |= 2;
                }
        }
    }
}

int DriveGrid::cellAt(Vec2 p) const {
    if (w == 0) return -1;
    int x = (int)floorf((p.x - org.x) / cell), y = (int)floorf((p.y - org.y) / cell);
    return x >= 0 && y >= 0 && x < w && y < h ? y * w + x : -1;
}

Vec2 DriveGrid::centre(int c) const { return {org.x + (c % w + 0.5f) * cell, org.y + (c / w + 0.5f) * cell}; }

bool DriveGrid::open(int c, int sa, int sb, const std::vector<unsigned char>* blocked) const {
    if (c < 0 || !(flag[c] & 1)) return false;
    if (stand[c] >= 0 && stand[c] != sa && stand[c] != sb) return false;
    if (blocked && (*blocked)[c]) return false;
    return true;
}

// the nearest open cell (within r cells), -1 = none
static int nearestOpen(const DriveGrid& g, Vec2 p, int sa, int sb, const std::vector<unsigned char>* blocked, int r) {
    int c0 = g.cellAt(p);
    if (c0 >= 0 && g.open(c0, sa, sb, blocked)) return c0;
    int cx = (int)floorf((p.x - g.org.x) / g.cell), cy = (int)floorf((p.y - g.org.y) / g.cell);
    int best = -1;
    float bd = 1e18f;
    for (int k = 1; k <= r && best < 0; k++)
        for (int y = cy - k; y <= cy + k; y++)
            for (int x = cx - k; x <= cx + k; x++) {
                if (std::max(abs(x - cx), abs(y - cy)) != k || x < 0 || y < 0 || x >= g.w || y >= g.h) continue;
                int c = y * g.w + x;
                if (!g.open(c, sa, sb, blocked)) continue;
                float d = dist(g.centre(c), p);
                if (d < bd) { bd = d; best = c; }
            }
    return best;
}

bool DriveGrid::route(Vec2 from, Vec2 to, int sa, int sb, const std::vector<GroundBox>& avoid, std::vector<Vec2>& out) const {
    out.clear();
    if (w == 0) return false;
    // stopped vehicles in the way: their cells are closed (not those right at the start or the end)
    std::vector<unsigned char> blocked;
    if (!avoid.empty()) {
        blocked.assign(flag.size(), 0);
        for (auto& b : avoid) {
            float R = std::sqrt(b.hl * b.hl + b.hw * b.hw) + cell;
            int x0 = std::max(0, (int)floorf((b.c.x - R - org.x) / cell)), x1 = std::min(w - 1, (int)floorf((b.c.x + R - org.x) / cell));
            int y0 = std::max(0, (int)floorf((b.c.y - R - org.y) / cell)), y1 = std::min(h - 1, (int)floorf((b.c.y + R - org.y) / cell));
            for (int y = y0; y <= y1; y++)
                for (int x = x0; x <= x1; x++) {
                    Vec2 d = centre(y * w + x) - b.c;
                    if (fabsf(dot(d, b.ax)) <= b.hl + cell * 0.5f && fabsf(dot(d, perp(b.ax))) <= b.hw + cell * 0.5f) blocked[y * w + x] = 1;
                }
        }
        for (Vec2 p : {from, to}) {
            int c = cellAt(p);
            if (c < 0) continue;
            for (int k = 0; k < 8; k++) {
                int x = c % w + DX[k], y = c / w + DY[k];
                if (x >= 0 && y >= 0 && x < w && y < h) blocked[y * w + x] = 0;
            }
            blocked[c] = 0;
        }
    }
    const std::vector<unsigned char>* bl = blocked.empty() ? nullptr : &blocked;
    int ca = nearestOpen(*this, from, sa, sb, bl, 10), cb = nearestOpen(*this, to, sa, sb, bl, 10);
    if (ca < 0 || cb < 0) return false;
    // A* on the grid
    size_t N = flag.size();
    std::vector<float> g(N, 1e18f);
    std::vector<int> par(N, -1);
    std::vector<unsigned char> closed(N, 0);
    typedef std::pair<float, int> QE;
    std::priority_queue<QE, std::vector<QE>, std::greater<QE>> q;
    Vec2 goal = centre(cb);
    auto hOf = [&](int c) { return dist(centre(c), goal); };
    g[ca] = 0;
    q.push({hOf(ca), ca});
    bool found = false;
    while (!q.empty()) {
        int c = q.top().second;
        q.pop();
        if (closed[c]) continue;
        closed[c] = 1;
        if (c == cb) { found = true; break; }
        int x = c % w, y = c / w;
        for (int k = 0; k < 8; k++) {
            int nx = x + DX[k], ny = y + DY[k];
            if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
            int nc = ny * w + nx;
            if (closed[nc] || !open(nc, sa, sb, bl)) continue;
            if (k >= 4 && (!open(y * w + nx, sa, sb, bl) || !open(ny * w + x, sa, sb, bl))) continue;   // no cutting corners
            float ng = g[c] + (k < 4 ? cell : cell * 1.4142f) * (flag[nc] & 2 ? 4.0f : 1.0f);
            if (ng < g[nc]) { g[nc] = ng; par[nc] = c; q.push({ng + hOf(nc), nc}); }
        }
    }
    if (!found) return false;
    std::vector<int> cells;
    for (int c = cb; c >= 0; c = par[c]) cells.push_back(c);
    std::reverse(cells.begin(), cells.end());
    // pull the string tight: straight on as long as every cell on the way is open
    auto los = [&](Vec2 a, Vec2 b) {
        int n = std::max(1, (int)ceilf(dist(a, b) / (cell * 0.4f)));
        for (int i = 0; i <= n; i++)
            {
                int c = cellAt(lerp(a, b, (float)i / n));
                if (!open(c, sa, sb, bl) || (flag[c] & 2)) return false;   // (not across the bays: those only cell by cell)
            }
        return true;
    };
    std::vector<Vec2> raw;
    raw.push_back(from);
    for (int c : cells) raw.push_back(centre(c));
    raw.push_back(to);
    out.push_back(from);
    size_t i = 0;
    while (i + 1 < raw.size()) {
        size_t j = raw.size() - 1;
        while (j > i + 1 && !los(raw[i], raw[j])) j--;
        out.push_back(raw[j]);
        i = j;
    }
    return true;
}

bool DriveGrid::reach(Vec2 from, Vec2 to, int sa, int sb) const {
    std::vector<Vec2> p;
    return route(from, to, sa, sb, {}, p);
}

// ---------------------------------------------------------------- can the vehicles get there?

namespace {
unsigned mixh(unsigned h, float v) {
    unsigned u;
    std::memcpy(&u, &v, 4);
    return h ^ (u + 0x9e3779b9u + (h << 6) + (h >> 2));
}
unsigned driveHash(const Airport& ap) {
    unsigned h = 41;
    for (auto* v : {&ap.aprons, &ap.vparks, &ap.terminals})
        for (auto& a : *v) { h = mixh(h, (float)a.kind); for (auto& p : a.pts) { h = mixh(h, p.x); h = mixh(h, p.y); } }
    for (auto& r : ap.roads) { h = mixh(h, r.width); for (auto& p : r.pts) { h = mixh(h, p.x); h = mixh(h, p.y); } }
    for (auto& r : ap.runways) { h = mixh(h, r.a.x); h = mixh(h, r.a.y); h = mixh(h, r.b.x); h = mixh(h, r.b.y); h = mixh(h, r.width); }
    for (auto& s : ap.stands) { h = mixh(h, s.pos.x); h = mixh(h, s.pos.y); h = mixh(h, s.rot); h = mixh(h, s.width); h = mixh(h, s.length); h = mixh(h, (float)s.use); }
    return h;
}
}  // namespace

std::string vehicleReachProblem(const Airport& ap) {
    static unsigned lastHash = 0;
    static std::string last;
    unsigned hh = driveHash(ap);
    if (hh == lastHash && lastHash != 0) return last;
    lastHash = hh;
    last.clear();
    if (ap.vparks.empty() || ap.stands.empty()) return last;
    DriveGrid g;
    g.build(ap);
    if (g.w == 0) return last;
    std::string bad;
    int nBad = 0;
    auto standReached = [&](Vec2 from, const Stand& s) {
        for (Vec2 to : {s.pos - s.nose() * (s.length * 0.5f + 4.5f), s.pos + s.side() * (s.width * 0.5f + 4.5f), s.pos - s.side() * (s.width * 0.5f + 4.5f)})
            if (g.reach(from, to, -1, -1)) return true;
        return false;
    };
    // where the vehicles start from: the middle of a park, the loading bay of a depot
    std::vector<Vec2> parks, depots;
    for (auto& v : ap.vparks) {
        if (v.pts.size() < 3) continue;
        if (!isDepot(v.kind)) { parks.push_back(polyCentroid(v.pts)); continue; }
        Vec2 p;
        float r;
        depotBay(v.pts, p, r);
        depots.push_back(p);
    }
    // every stand: reached from a vehicle park (private aircraft need the fuel truck and the tug too)
    for (auto& s : ap.stands) {
        if (parks.empty()) continue;
        bool ok = false;
        for (Vec2 from : parks) if (!ok && standReached(from, s)) ok = true;
        if (!ok && nBad++ < 4) bad += (bad.empty() ? "" : ", ") + std::string("STAND ") + s.name;
    }
    // every park: its vehicles reach at least one stand; every depot: the fuel trucks reach it from a park
    size_t pi = 0, di = 0;
    for (auto& v : ap.vparks) {
        if (v.pts.size() < 3) continue;
        bool ok = false;
        if (isDepot(v.kind)) {
            Vec2 at = depots[di++];
            if (parks.empty()) { for (auto& s : ap.stands) if (!ok && s.use == 0 && standReached(at, s)) ok = true; }
            else for (Vec2 from : parks) if (!ok && g.reach(from, at, -1, -1)) ok = true;
            if (!ok && nBad++ < 4) bad += (bad.empty() ? "" : ", ") + std::string("FUEL DEPOT ") + v.name;
            continue;
        }
        Vec2 at = parks[pi++];
        for (auto& s : ap.stands) if (!ok && s.use == 0 && standReached(at, s)) ok = true;
        if (!ok && nBad++ < 4) bad += (bad.empty() ? "" : ", ") + std::string("VEHICLE PARK ") + v.name;
    }
    if (nBad) {
        char b[160];
        snprintf(b, sizeof b, "%d PLACE(S) THE VEHICLES CANNOT DRIVE BETWEEN ON APRONS AND ROADS: ", nBad);
        last = b + bad + (nBad > 4 ? " ..." : "") +
               ". DO THIS: DRAW A SERVICE ROAD BETWEEN THE VEHICLE PARK (OR FUEL DEPOT) AND THAT APRON, OR PUT IT ON THE APRON - VEHICLES DRIVE ON APRONS AND ROADS ONLY, UNTIL THEN THEY CROSS THE GRASS";
    }
    return last;
}

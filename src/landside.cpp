// landside.cpp - car parks, stations and the ways on foot between them and the terminals (landside.h).
#include "landside.h"
#include "termnav.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <queue>

namespace {

const FreeKindDef kKinds[FK_KINDS] = {
    {"FREE ZONE", "", "FZ", "PAVED GROUND IN FRONT OF THE TERMINAL: NOTHING HAPPENS ON IT", 0, 0, 100, 60},
    {"CAR PARK", "P", "P", "PASSENGERS LEAVE THEIR CARS HERE AND PAY FOR IT. CHEAP, BUT IT NEEDS ROOM: ABOUT 25 M2 A CAR", 18, 16, 60, 100},
    {"GARAGE", "P", "PG", "A CAR PARK ON SEVERAL LEVELS: MANY CARS CLOSE TO THE DOOR", 24, 22, 38, 70},
    {"BUS STATION", "BUS", "BUS", "BUSES TO THE CITY: 300 PEOPLE AN HOUR FOR EVERY STOP", 26, 12, 14, 60},
    {"METRO STATION", "M", "METRO", "AN UNDERGROUND TRAIN EVERY FOUR MINUTES. SMALL, AND IT TAKES THE MOST PEOPLE", 14, 10, 16, 24},
    {"RAILWAY STATION", "RAIL", "RAIL", "A LONG-DISTANCE TRAIN EVERY QUARTER OF AN HOUR FROM EACH TRACK", 70, 14, 24, 130},
    {"TAXI RANK", "TAXI", "TAXI", "TAXIS WAIT HERE. SMALL AND CHEAP: GOOD RIGHT BESIDE THE DOOR", 14, 7, 10, 40},
};

unsigned mix(unsigned h, float v) {
    unsigned u;
    std::memcpy(&u, &v, 4);
    return (h ^ u) * 16777619u + (h >> 13);
}
unsigned mix(unsigned h, const std::vector<Vec2>& p) {
    for (auto& q : p) { h = mix(h, q.x); h = mix(h, q.y); }
    return mix(h, (float)p.size());
}

// Is a box of that size inside the outline?
bool fits(const std::vector<Vec2>& pts, Vec2 c, Vec2 ax, float l, float w) {
    Vec2 s = perp(ax);
    for (int i = -1; i <= 1; i++)
        for (int j = -1; j <= 1; j += 2)
            if (!insideOrOn(c + ax * (i * l * 0.5f) + s * (j * w * 0.5f), pts, 0.1f)) return false;
    return true;
}

void layOut(const PolyArea& p, LandLayout& o) {
    o = LandLayout();
    const size_t n = p.pts.size();
    if (n < 3) return;
    // along the longest side
    float best = 0;
    o.ax = {1, 0};
    for (size_t i = 0; i < n; i++) {
        Vec2 d = p.pts[(i + 1) % n] - p.pts[i];
        if (len(d) > best) { best = len(d); o.ax = normalize(d); }
    }
    auto size = [&](Vec2 ax, float& u0, float& u1, float& v0, float& v1) {
        Vec2 s = perp(ax);
        u0 = v0 = 1e9f; u1 = v1 = -1e9f;
        for (auto& q : p.pts) { float u = dot(q, ax), v = dot(q, s); u0 = std::min(u0, u); u1 = std::max(u1, u); v0 = std::min(v0, v); v1 = std::max(v1, v); }
    };
    float u0, u1, v0, v1;
    size(o.ax, u0, u1, v0, v1);
    if (v1 - v0 > u1 - u0 + 0.5f) { o.ax = perp(o.ax); size(o.ax, u0, u1, v0, v1); }
    const Vec2 ax = o.ax, sd = perp(ax);
    o.L = u1 - u0;
    o.W = v1 - v0;
    o.c = ax * ((u0 + u1) * 0.5f) + sd * ((v0 + v1) * 0.5f);
    const float rot = atan2f(ax.y, ax.x);
    auto at = [&](float u, float v) { return ax * u + sd * v; };
    const FreeKindDef& K = freeKind(p.kind);
    auto small = [&]() {
        char b[160];
        snprintf(b, sizeof b, "TOO SMALL: %.0f x %.0f M. DO THIS: MAKE IT AT LEAST %.0f x %.0f M", o.L, o.W, K.minL, K.minW);
        o.problem = b;
    };
    if (p.kind == FK_PLAIN) return;
    if (o.L < K.minL - 0.5f || o.W < K.minW - 0.5f) { small(); return; }
    switch (p.kind) {
        case FK_CARPARK:
        case FK_GARAGE: {
            o.levels = p.kind == FK_GARAGE ? garageLevels(p) : 1;
            const float edge = p.kind == FK_GARAGE ? 1.2f : 0.6f, bw = 2.5f, bd = 5.0f, aisle = 6.0f;
            // rows of bays in pairs with an aisle between them; as many as there is room for, in the middle
            float H = o.W - 2 * edge, mod = 2 * bd + aisle;
            int pairs = (int)((H + 0.01f) / mod);
            bool half = H - pairs * mod >= bd + aisle;
            float used = pairs * mod + (half ? bd + aisle : 0), v = v0 + edge + (H - used) * 0.5f;
            const float gap = p.kind == FK_GARAGE ? 5.0f : 4.0f;   // the lanes at the two ends
            int along = (int)((o.L - 2 * edge - 2 * gap) / bw);
            float us = (u0 + u1) * 0.5f - along * bw * 0.5f;
            auto row = [&](float vv, float face) {
                for (int i = 0; i < along; i++) {
                    Vec2 c = at(us + (i + 0.5f) * bw, vv);
                    if (p.kind == FK_CARPARK && i % 24 == 23) continue;          // a tree, and room to walk
                    if (!fits(p.pts, c, sd, bd, bw)) continue;
                    if (p.kind == FK_GARAGE && i < 4 && vv < v0 + o.W * 0.5f) continue;   // the ramp
                    o.bays.push_back({c, rot + face * kPi * 0.5f});
                }
            };
            for (int k = 0; k < pairs; k++, v += mod) { row(v + bd * 0.5f, -1); row(v + bd + aisle + bd * 0.5f, 1); }
            if (half) row(v + bd * 0.5f, -1);
            if (o.bays.empty()) { small(); return; }
            o.cars = (int)o.bays.size() * o.levels;
            o.perHour = o.cars * 0.9f;
            break;
        }
        case FK_BUS: {
            // islands with a lane on one side of each; the stops behind one another
            int lanes = std::max(1, (int)((o.W + 1) / 12)), along = std::max(1, (int)((o.L - 4) / 19));
            float dv = o.W / lanes;
            for (int l = 0; l < lanes; l++)
                for (int k = 0; k < along && o.bays.size() < 24; k++) {
                    float u = (u0 + u1) * 0.5f + (k - (along - 1) * 0.5f) * ((o.L - 4) / along), v = v0 + dv * (l + 0.5f);
                    Vec2 c = at(u, v - 2.6f);
                    if (!fits(p.pts, c, ax, 12.5f, 3.0f)) continue;
                    o.bays.push_back({c, rot});
                    for (int q = 0; q < 14; q++) o.wait.push_back({at(u - 5.5f + (q % 7) * 1.7f, v + 1.4f + (q / 7) * 1.1f), rot - kPi * 0.5f});
                }
            if (o.bays.empty()) { small(); return; }
            o.period = 600; o.dwell = 70;
            o.perHour = 300.0f * o.bays.size();
            break;
        }
        case FK_METRO:
            o.hall = {o.c, rot};
            o.period = 240; o.dwell = 30;
            o.perHour = 3000;
            o.wait.push_back({o.c, rot});
            break;
        case FK_TRAIN: {
            int tracks = o.W >= 22 ? 2 : 1;
            float tv = v0 + 3.2f;
            o.tracks.push_back({at((u0 + u1) * 0.5f, tv), rot});
            if (tracks == 2) o.tracks.push_back({at((u0 + u1) * 0.5f, v1 - 3.2f), rot});
            // the platform lies beside the first track (and between the two)
            float pv0 = v0 + 5.0f, pv1 = tracks == 2 ? v1 - 5.0f : v1 - 1.0f;
            int np = (int)((o.L - 16) / 1.6f);
            for (int q = 0; q < np * 3 && q < 400; q++) {
                float u = u0 + 8 + (q % np) * 1.6f;
                int r = q / np;
                float v = r == 0 ? pv0 + 1.0f : r == 1 ? (tracks == 2 ? pv1 - 1.0f : pv0 + 2.1f) : (tracks == 2 ? pv0 + 2.1f : pv0 + 3.2f);
                if (v < pv1 - 0.3f) o.wait.push_back({at(u, v), rot + (r == 1 && tracks == 2 ? kPi * 0.5f : -kPi * 0.5f)});
            }
            o.hall = {at((u0 + u1) * 0.5f, (pv0 + pv1) * 0.5f), rot};
            o.period = 900; o.dwell = 150;
            o.perHour = 1600.0f * tracks;
            break;
        }
        default: {   // taxis: files of cars, people queue at the head
            int files = std::max(1, (int)((o.W - 3.0f) / 3.2f)), along = std::max(1, (int)((o.L - 4) / 6.2f));
            for (int f = 0; f < files; f++)
                for (int k = 0; k < along && o.bays.size() < 60; k++) {
                    Vec2 c = at(u1 - 4.5f - k * 6.2f, v0 + 1.8f + f * 3.2f);
                    if (fits(p.pts, c, ax, 4.6f, 2.0f)) o.bays.push_back({c, rot});
                }
            if (o.bays.empty()) { small(); return; }
            for (int q = 0; q < (int)(o.L / 1.0f) - 4 && q < 40; q++) o.wait.push_back({at(u1 - 3.0f - q * 1.0f, v1 - 0.8f), rot});
            o.perHour = 26.0f * o.bays.size();
            break;
        }
    }
    for (size_t i = o.wait.size(); i-- > 0;) if (!pointInPoly(o.wait[i].pos, p.pts)) o.wait.erase(o.wait.begin() + i);
    if (o.wait.empty()) o.wait.push_back({o.c, rot});
    o.ok = true;
}

// The ground around the terminals as a grid: where can people walk outdoors?
struct Yard {
    static constexpr float cell = 4.0f;
    Vec2 org;
    int w = 0, h = 0;
    std::vector<unsigned char> shut;
    std::vector<float> d;
    std::vector<int> from;
    Vec2 centre(int i) const { return {org.x + (i % w + 0.5f) * cell, org.y + (i / w + 0.5f) * cell}; }
    int at(Vec2 p) const {
        int x = (int)floorf((p.x - org.x) / cell), y = (int)floorf((p.y - org.y) / cell);
        return x < 0 || y < 0 || x >= w || y >= h ? -1 : y * w + x;
    }
    void fill(const std::vector<Vec2>& poly, float grow, unsigned char v, bool only = false, unsigned char old = 0) {
        if (poly.size() < 3) return;
        Vec2 a = poly[0], b = poly[0];
        for (auto& q : poly) { a.x = std::min(a.x, q.x); a.y = std::min(a.y, q.y); b.x = std::max(b.x, q.x); b.y = std::max(b.y, q.y); }
        int x0 = std::max(0, (int)((a.x - grow - org.x) / cell)), x1 = std::min(w - 1, (int)((b.x + grow - org.x) / cell));
        int y0 = std::max(0, (int)((a.y - grow - org.y) / cell)), y1 = std::min(h - 1, (int)((b.y + grow - org.y) / cell));
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                int i = y * w + x;
                if (only && shut[i] != old) continue;
                Vec2 c = centre(i);
                if (grow > 0 ? insideOrOn(c, poly, grow) : pointInPoly(c, poly)) shut[i] = v;
            }
    }
    bool clear(Vec2 a, Vec2 b) const {
        float L = dist(a, b);
        int n = (int)(L / 1.5f) + 1;
        for (int i = 0; i <= n; i++) { int c = at(lerp(a, b, (float)i / n)); if (c < 0 || shut[c] == 1) return false; }
        return true;
    }
    // walking distances from a point, as far as limit
    void flood(Vec2 p, float limit) {
        d.assign((size_t)w * h, 1e9f);
        from.assign((size_t)w * h, -1);
        int s = at(p);
        if (s < 0) return;
        typedef std::pair<float, int> E;
        std::priority_queue<E, std::vector<E>, std::greater<E>> q;
        d[s] = 0;
        q.push({0, s});
        while (!q.empty()) {
            E e = q.top();
            q.pop();
            if (e.first > d[e.second] + 1e-3f) continue;
            int x = e.second % w, y = e.second / w;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    int nx = x + dx, ny = y + dy;
                    if ((!dx && !dy) || nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                    int j = ny * w + nx;
                    if (shut[j] == 1 || (dx && dy && (shut[y * w + nx] == 1 || shut[ny * w + x] == 1))) continue;
                    float c = e.first + cell * (dx && dy ? 1.41421f : 1.0f);
                    if (c < d[j] && c < limit) { d[j] = c; from[j] = e.second; q.push({c, j}); }
                }
        }
    }
};

void plan(const Airport& ap, LandPlan& out) {
    out.places.clear();
    Vec2 mn{1e9f, 1e9f}, mx{-1e9f, -1e9f};
    auto grow = [&](const std::vector<Vec2>& p) { for (auto& q : p) { mn.x = std::min(mn.x, q.x); mn.y = std::min(mn.y, q.y); mx.x = std::max(mx.x, q.x); mx.y = std::max(mx.y, q.y); } };
    for (size_t i = 0; i < ap.freezones.size(); i++) {
        const PolyArea& p = ap.freezones[i];
        if (p.kind <= FK_PLAIN || p.kind >= FK_KINDS) continue;
        LandPlace k;
        k.index = (int)i;
        k.id = p.id;
        k.kind = p.kind;
        k.name = p.name;
        k.lay = &landLayout(p);
        k.problem = k.lay->problem;
        out.places.push_back(k);
        grow(p.pts);
    }
    if (out.places.empty()) return;
    struct Door { int term, item; Vec2 p; };
    std::vector<Door> doors;
    for (size_t t = 0; t < ap.terminals.size(); t++) {
        grow(ap.terminals[t].pts);
        for (auto& d : navFor(ap.terminals[t]).doors) if (d.floor == 0 && doors.size() < 40) doors.push_back({(int)t, d.item, d.kerb});
    }
    if (!doors.empty()) {
        Yard y;
        const float m = 60;
        y.org = {mn.x - m, mn.y - m};
        y.w = std::min(1200, (int)((mx.x - mn.x + 2 * m) / Yard::cell) + 1);
        y.h = std::min(1200, (int)((mx.y - mn.y + 2 * m) / Yard::cell) + 1);
        y.shut.assign((size_t)y.w * y.h, 0);
        for (auto& a : ap.aprons) y.fill(a.pts, 0, 1);
        for (auto& a : ap.taxiways) y.fill(a.pts, 0, 1);
        for (auto& a : ap.vparks) y.fill(a.pts, 0, 1);
        for (auto& a : ap.towers) y.fill(a.pts, 0, 1);
        for (auto& a : ap.terminals) y.fill(a.pts, 0, 1);
        for (auto& r : ap.runways) {
            Vec2 d = normalize(r.b - r.a), s = perp(d) * (r.width * 0.5f + 40);
            y.fill({r.a - d * 60.0f - s, r.b + d * 60.0f - s, r.b + d * 60.0f + s, r.a - d * 60.0f + s}, 0, 1);
        }
        for (auto& k : out.places) if (k.kind != FK_CARPARK) y.fill(ap.freezones[k.index].pts, 0, 1);   // (across an open car park people walk)
        // in front of a door there is always room
        for (auto& d : doors) { int c = y.at(d.p); if (c >= 0) y.shut[c] = 0; }
        for (auto& d : doors) {
            y.flood(d.p, kLandWalk + 60);
            for (auto& k : out.places) {
                if (!k.lay->ok) continue;
                const std::vector<Vec2>& o = ap.freezones[k.index].pts;
                // the point of its edge that is reached soonest
                float bd = 1e9f;
                int bc = -1;
                Vec2 bp;
                for (size_t i = 0; i < o.size(); i++) {
                    Vec2 a = o[i], b = o[(i + 1) % o.size()];
                    int n = std::max(1, (int)(dist(a, b) / 4));
                    for (int j = 0; j < n; j++) {
                        Vec2 q = lerp(a, b, (j + 0.5f) / n);
                        Vec2 nrm = normalize(perp(b - a));
                        for (int s = -1; s <= 1; s += 2) {
                            int c = y.at(q + nrm * (s * 3.5f));
                            if (c < 0 || y.d[c] >= 1e8f) continue;
                            // (towards the middle: people go to the platform, not to its far corner)
                            float w = y.d[c] + 3 + dist(q, k.lay->c) * 0.5f;
                            if (w < bd) { bd = w; bc = c; bp = q; }
                        }
                    }
                }
                if (bc < 0) continue;
                std::vector<Vec2> raw;
                for (int c = bc; c >= 0; c = y.from[c]) raw.push_back(y.centre(c));
                std::reverse(raw.begin(), raw.end());
                raw.front() = d.p;
                LandWay way;
                way.term = d.term;
                way.item = d.item;
                way.pts.push_back(raw[0]);
                for (size_t i = 0; i + 1 < raw.size();) {   // straight on as far as nothing is in the way
                    size_t j = raw.size() - 1;
                    while (j > i + 1 && !y.clear(raw[i], raw[j])) j--;
                    way.pts.push_back(raw[j]);
                    i = j;
                }
                way.pts.push_back(bp);
                for (size_t i = 0; i + 1 < way.pts.size(); i++) way.len += dist(way.pts[i], way.pts[i + 1]);
                if (way.len <= kLandWalk) k.ways.push_back(std::move(way));
            }
        }
    }
    for (auto& k : out.places) {
        if (!k.problem.empty() || !k.ways.empty()) continue;
        k.problem = doors.empty() ? "NO TERMINAL HAS AN ENTRANCE DOOR YET. DO THIS: EDIT THE TERMINAL'S GROUND FLOOR, PUT AN ENTRANCE INTO THE OUTER WALL"
                                  : "NO ENTRANCE DOOR WITHIN 650 M ON FOOT (NOT ACROSS APRONS, TAXIWAYS OR RUNWAYS). DO THIS: MOVE IT NEARER TO THE ENTRANCE SIDE OF THE TERMINAL";
    }
}

}  // namespace

const FreeKindDef& freeKind(int kind) { return kKinds[kind > 0 && kind < FK_KINDS ? kind : 0]; }

int garageLevels(const PolyArea& p) { return std::max(2, std::min(kGarageMax, (int)std::lround(p.height / kGarageLevel))); }

const LandLayout& landLayout(const PolyArea& p) {
    struct Kept { unsigned key = 0; LandLayout l; };
    static std::map<unsigned, std::unique_ptr<Kept>> kept;   // by the shape: a design that is loaded again finds it
    unsigned h = mix(mix(2166136261u, p.pts), (float)p.kind);
    if (p.kind == FK_GARAGE) h = mix(h, (float)garageLevels(p));
    auto& k = kept[h];
    if (!k) {
        if (kept.size() > 600) { kept.clear(); return landLayout(p); }
        k = std::make_unique<Kept>();
        layOut(p, k->l);
    }
    return k->l;
}

const LandPlan& landPlan(const Airport& ap) {
    static LandPlan kept[3];
    static int turn = 0;
    unsigned h = 2166136261u;
    bool any = false;
    for (auto& f : ap.freezones) {
        if (f.kind <= FK_PLAIN) continue;
        any = true;
        h = mix(mix(mix(h, f.pts), (float)f.kind), f.kind == FK_GARAGE ? (float)garageLevels(f) : 0.0f);
        h = mix(h, (float)f.id);
        for (char c : f.name) h = mix(h, (float)c);
    }
    static const LandPlan none;
    if (!any) return none;
    for (auto& t : ap.terminals) {
        h = mix(h, t.pts);
        if (!t.floors.empty()) for (auto& it : t.floors[0].items) if (it.type == ItemType::Entrance) { h = mix(mix(h, it.pos.x), it.pos.y); h = mix(h, (float)it.id); }
    }
    for (auto* v : {&ap.aprons, &ap.taxiways, &ap.vparks, &ap.towers}) for (auto& p : *v) h = mix(h, p.pts);
    for (auto& r : ap.runways) { h = mix(mix(h, r.a.x), r.a.y); h = mix(mix(h, r.b.x), r.b.y); h = mix(h, r.width); }
    if (!h) h = 1;
    for (auto& k : kept) if (k.key == h) {
        // (the layouts live in a store of their own that may have been emptied)
        bool sound = true;
        for (auto& p : k.places) {
            if (p.index >= (int)ap.freezones.size()) { sound = false; break; }
            p.lay = &landLayout(ap.freezones[p.index]);
        }
        if (sound) return k;
        k.key = 0;
    }
    LandPlan& k = kept[turn++ % 3];
    plan(ap, k);
    k.key = h;
    return k;
}

static double offsetOf(const LandLayout& l, int id, int lane) {
    int n = std::max(1, l.lanes());
    return l.period * (lane % n) / n + (id * 37) % 60;
}
double landArrival(const LandLayout& l, int id, int lane, double t) {
    if (l.period <= 0) return t;
    double o = offsetOf(l, id, lane);
    return floor((t - o) / l.period) * l.period + o;
}
double landDeparture(const LandLayout& l, int id, int lane, double t) {
    if (l.period <= 0) return t;
    double d = landArrival(l, id, lane, t) + l.dwell;
    return d > t ? d : d + l.period;
}

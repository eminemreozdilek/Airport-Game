// sim_ground.cpp - what happens around a parked aircraft: stairs or bridge, buses, baggage, fuel,
// cleaning, boarding and the pushback tug; the service vehicles and how they drive; the passengers
// and crews walking between the aircraft and the terminal; the airline contracts; the rules text.
#include "sim.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <initializer_list>

namespace {

float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
unsigned hashU(unsigned x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
float hash01(unsigned x) { return (hashU(x) & 0xffffff) / 16777216.0f; }
Vec2 dirOf(float rot) { return {cosf(rot), sinf(rot)}; }
float angDiff(float a, float b) {
    float d = fmodf(a - b, 2 * kPi);
    if (d > kPi) d -= 2 * kPi;
    if (d < -kPi) d += 2 * kPi;
    return d;
}

const float kWalk = 1.35f;

// ---------------------------------------------------------------- vehicle routes over the apron

struct Rect { Vec2 c, n, s; float hl, hw; };
bool inRect(const Rect& r, Vec2 p) {
    Vec2 d = p - r.c;
    return fabsf(dot(d, r.n)) < r.hl && fabsf(dot(d, r.s)) < r.hw;
}
bool segRect(const Rect& r, Vec2 p, Vec2 q) {
    float o[2] = {dot(p - r.c, r.n), dot(p - r.c, r.s)};
    float e[2] = {dot(q - r.c, r.n), dot(q - r.c, r.s)};
    float lim[2] = {r.hl, r.hw};
    float t0 = 0, t1 = 1;
    for (int k = 0; k < 2; k++) {
        float d = e[k] - o[k];
        if (fabsf(d) < 1e-6f) {
            if (fabsf(o[k]) > lim[k]) return false;
            continue;
        }
        float u0 = (-lim[k] - o[k]) / d, u1 = (lim[k] - o[k]) / d;
        if (u0 > u1) std::swap(u0, u1);
        t0 = std::max(t0, u0);
        t1 = std::min(t1, u1);
        if (t0 > t1) return false;
    }
    return true;
}
bool segSeg(Vec2 a, Vec2 b, Vec2 c, Vec2 d) {
    float d1 = cross(b - a, c - a), d2 = cross(b - a, d - a), d3 = cross(d - c, a - c), d4 = cross(d - c, b - c);
    return ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0));
}
bool segPoly(const std::vector<Vec2>& poly, Vec2 p, Vec2 q) {
    size_t n = poly.size();
    if (n < 3) return false;
    for (size_t i = 0; i < n; i++) if (segSeg(p, q, poly[i], poly[(i + 1) % n])) return true;
    return pointInPoly((p + q) * 0.5f, poly);
}

// Vehicles drive straight lines between the corners of the stands: never across a stand (except the
// one they serve) and never through a building. Appends the way from 'from' to 'to' to out.
void apronRoute(const Airport& ap, Vec2 from, Vec2 to, std::vector<Vec2>& out) {
    auto push = [&](Vec2 p) { if (out.empty() || dist(out.back(), p) > 0.3f) out.push_back(p); };
    std::vector<Rect> rects;
    for (auto& s : ap.stands) rects.push_back({s.pos, s.nose(), s.side(), s.length * 0.5f + 1.5f, s.width * 0.5f + 1.5f});
    std::vector<Vec2> pts = {from, to};
    for (auto& s : ap.stands)
        for (int k = 0; k < 4; k++) {
            Vec2 p = s.pos + s.nose() * ((k & 1 ? 1.0f : -1.0f) * (s.length * 0.5f + 4.5f)) +
                     s.side() * ((k & 2 ? 1.0f : -1.0f) * (s.width * 0.5f + 4.5f));
            bool bad = false;
            for (auto& r : rects) if (inRect(r, p)) bad = true;
            for (auto& t : ap.terminals) if (t.pts.size() >= 3 && pointInPoly(p, t.pts)) bad = true;
            if (!bad) pts.push_back(p);
        }
    auto freeSeg = [&](Vec2 p, Vec2 q) {
        for (auto& r : rects) {
            if (inRect(r, p) || inRect(r, q)) continue;
            if (segRect(r, p, q)) return false;
        }
        for (auto& t : ap.terminals) if (segPoly(t.pts, p, q)) return false;
        return true;
    };
    size_t n = pts.size();
    std::vector<float> best(n, 1e18f);
    std::vector<int> via(n, -1);
    std::vector<char> done(n, 0);
    best[0] = 0;
    for (;;) {
        int u = -1;
        for (size_t i = 0; i < n; i++) if (!done[i] && best[i] < 1e17f && (u < 0 || best[i] < best[u])) u = (int)i;
        if (u < 0 || u == 1) break;
        done[u] = 1;
        for (size_t v = 0; v < n; v++) {
            if (done[v]) continue;
            float c = best[u] + dist(pts[u], pts[v]);
            if (c >= best[v] || !freeSeg(pts[u], pts[v])) continue;
            best[v] = c;
            via[v] = u;
        }
    }
    if (best[1] > 1e17f) { push(to); return; }
    std::vector<Vec2> rev;
    for (int k = 1; k != 0; k = via[k]) rev.push_back(pts[k]);
    for (auto it = rev.rbegin(); it != rev.rend(); ++it) push(*it);
}

Vec2 polyAt(const std::vector<Vec2>& p, const std::vector<float>& cum, float s) {
    size_t n = p.size();
    if (n == 0) return {0, 0};
    if (s <= 0 || n == 1) return p[0];
    if (s >= cum.back()) return p[n - 1];
    size_t i = 1;
    while (i + 1 < n && cum[i] < s) i++;
    float seg = cum[i] - cum[i - 1];
    return lerp(p[i - 1], p[i], seg > 1e-4f ? (s - cum[i - 1]) / seg : 0.0f);
}

void setPath(SimVehicle& v, const std::vector<Vec2>& p) {
    v.path = p;
    v.cum.assign(p.size(), 0);
    for (size_t i = 1; i < p.size(); i++) v.cum[i] = v.cum[i - 1] + dist(p[i - 1], p[i]);
    v.s = 0;
}

// Parking bays of a vehicle park, lined up along its longest edge.
void baySlots(const PolyArea& vp, float vl, float bay, int cap, std::vector<Vec2>& out, float& rot) {
    if (vp.pts.size() < 3) return;
    Vec2 ax = {1, 0};
    float best = 0;
    for (size_t i = 0; i < vp.pts.size(); i++) {
        Vec2 e = vp.pts[(i + 1) % vp.pts.size()] - vp.pts[i];
        if (len(e) > best) { best = len(e); ax = normalize(e); }
    }
    Vec2 ay = perp(ax), o = polyCentroid(vp.pts);
    float row = vl + 4.0f;
    rot = atan2f(ay.y, ay.x);
    for (int j = -6; j <= 6 && (int)out.size() < cap; j++)
        for (int i = -20; i <= 20 && (int)out.size() < cap; i++) {
            Vec2 c = o + ax * (i * bay) + ay * (j * row);
            Vec2 h = ay * (vl * 0.5f + 0.5f), w = ax * (bay * 0.4f);
            if (!pointInPoly(c + h + w, vp.pts) || !pointInPoly(c + h - w, vp.pts) ||
                !pointInPoly(c - h + w, vp.pts) || !pointInPoly(c - h - w, vp.pts)) continue;
            out.push_back(c);
        }
}

// ---------------------------------------------------------------- where people walk

// How a stand is served. The bridge needs a gate; small aircraft bring their own stairs.
struct Mode { bool ga, small, jet, bus, ownStairs; };
Mode modeOf(const Airport& ap, const Stand& s, const Flight& f) {
    Mode m;
    m.ga = f.airline < 0;
    m.small = m.ga || f.ac->code == 'A';
    m.jet = s.boarding == Boarding::Jetway && jetGeom(ap, s, f.ac).ok;
    m.bus = !m.jet && s.boarding == Boarding::Bus;
    m.ownStairs = !m.jet && (s.boarding == Boarding::Walk || m.small);
    return m;
}

struct Door { bool ok = false; const PolyArea* t = nullptr; int fi = 0; Vec2 pos, out; bool plain = false; };

Door wallDoor(const PolyArea& t, const TermItem& it, int fi) {
    Door d;
    d.ok = true;
    d.t = &t;
    d.fi = fi;
    d.pos = it.pos;
    d.out = dirOf(it.rot);
    Vec2 on, o;
    if (nearestWall(t, it.pos, on, o)) { d.pos = on; d.out = o; }
    return d;
}

// The door of the terminal that the passengers of a stand use: its gate. A stand without a gate
// (old designs) uses the nearest wall, and its passengers are not followed indoors.
Door standDoorOf(const Airport& ap, const Stand& s) {
    const PolyArea* t = nullptr;
    int fi = 0;
    const TermItem* g = ap.gateOfStand(s, &t, &fi);
    if (g && t) return wallDoor(*t, *g, fi);
    Door dw;
    Vec2 front = s.pos + s.nose() * (s.length * 0.5f);
    float bestW = 1e18f;
    for (auto& tt : ap.terminals) {
        if (tt.pts.size() < 3) continue;
        Vec2 on, o;
        if (!nearestWall(tt, front, on, o)) continue;
        float dd = dist(on, front);
        if (dd < bestW) { bestW = dd; dw.ok = true; dw.t = &tt; dw.fi = 0; dw.pos = on; dw.out = o; dw.plain = true; }
    }
    return dw;
}

struct WP { Vec2 p; float h; int tag; };   // tag: -1 outdoors, -2 out of sight

// From the aircraft door to the terminal door (or into the bus), in that order.
void walkApron(const Airport& ap, const Stand& s, const AircraftInfo* ac, const Door& d, const Mode& m, std::vector<WP>& w) {
    float fwd, side, sill;
    aircraftDoor(ac, fwd, side, sill);
    Vec2 n = s.nose(), sd = s.side();
    Vec2 door = s.pos + n * fwd + sd * side;
    if (m.jet) {
        JetGeom g = jetGeom(ap, s, ac);
        w.push_back({g.door, sill, -2});
        w.push_back({g.cab, sill, -2});
        w.push_back({g.rotunda, sill, -2});
        w.push_back({g.gate, g.hGate, -2});
        return;
    }
    float run = std::max(3.0f, sill * 1.5f);
    w.push_back({door - sd * 0.6f, sill, -2});
    Vec2 foot;
    if (m.ownStairs) {
        foot = door + sd * (0.4f + sill * 1.3f);
        w.push_back({door + sd * 0.3f, sill, -1});
        w.push_back({foot, 0, -1});
    } else {
        w.push_back({door + sd * 1.4f, sill, -1});
        w.push_back({door + sd * (1.4f + run), 0.45f, -1});
        foot = door + sd * (2.6f + run);
        w.push_back({foot, 0, -1});
    }
    if (m.bus) {
        Vec2 busC = door + sd * (run + 7.0f) + n * 4.0f;
        w.push_back({busC - sd * 1.7f, 0, -1});
        w.push_back({busC, 0.4f, -2});
        return;
    }
    Vec2 lane = s.pos + n * (s.length * 0.5f + 1.0f) + sd * dot(foot + sd * 1.5f - s.pos, sd);
    w.push_back({lane, 0, -1});
    if (d.ok) w.push_back({d.pos + d.out * 1.0f, 0, -1});
    else w.push_back({lane + n * 40.0f, 0, -1});
}

}  // namespace

// ---------------------------------------------------------------- shared geometry

bool standWalkDoor(const Airport& ap, const Stand& s, Vec2& pos, Vec2& out) {
    if (ap.gateOfStand(s)) return false;
    Door d = standDoorOf(ap, s);
    if (!d.ok || !d.plain || dist(d.pos, s.pos) > 220) return false;
    pos = d.pos;
    out = d.out;
    return true;
}

float floorBaseOf(const PolyArea& t, int fi) {
    float b = 0;
    for (int i = 0; i < fi && i < (int)t.floors.size(); i++) b += t.floors[i].height;
    return b;
}

JetGeom jetGeom(const Airport& ap, const Stand& s, const AircraftInfo* ac) {
    JetGeom g;
    const PolyArea* t = nullptr;
    int fi = 0;
    const TermItem* gate = ap.findGate(s.gateId, &t, &fi);
    if (!gate || !t) return g;
    g.hGate = floorBaseOf(*t, fi) + 0.3f;
    g.gate = gate->pos;
    g.out = normalize(s.pos - gate->pos);
    nearestWall(*t, gate->pos, g.gate, g.out);
    float sill = 3.4f;
    g.door = s.door() + s.side() * 1.9f;
    if (ac) {
        float fwd, side;
        aircraftDoor(ac, fwd, side, sill);
        g.door = s.pos + s.nose() * fwd + s.side() * side;
    }
    g.hDoor = sill;
    jetwayLayout(g.gate, g.out, g.door, s.side(), g.rotunda, g.cab);
    g.ok = true;
    return g;
}

double offerSlotMinute(const Offer& o, int offerIdx, int k) {
    double m = o.firstMin + (o.perDay > 1 ? (double)(o.lastMin - o.firstMin) * k / (o.perDay - 1) : 0.0);
    return m + (double)((offerIdx * 7 + k * 3) % 5) + o.shift;
}

// ---------------------------------------------------------------- contracts

std::string Sim::offerProblem(int i, int* conflicts, int* downgrades) const {
    if (conflicts) *conflicts = 0;
    if (downgrades) *downgrades = 0;
    const Offer& o = offers[i];
    const AircraftInfo* ac = aircraftById(o.type);
    if (!ac) return "UNKNOWN AIRCRAFT TYPE";
    if (!ap || standNode.size() != ap->stands.size()) return "NO AIRPORT";
    bool size = false, zoneOk = false, linked = false;
    for (size_t si = 0; si < ap->stands.size(); si++) {
        const Stand& s = ap->stands[si];
        if (s.use != 0 || ac->span > s.width - 0.1f || ac->L > s.length - 1.0f) continue;
        size = true;
        if (o.intl != (si < standIntl.size() && standIntl[si] != 0)) continue;
        zoneOk = true;
        if (standNode[si] >= 0) linked = true;
    }
    char b[120];
    if (!size) {
        snprintf(b, sizeof b, "NO AIRLINE STAND BIG ENOUGH - NEEDS %d M WIDE, %d M LONG (CODE %c)", (int)ceilf(ac->span + 0.1f), (int)ceilf(ac->L + 1.0f), ac->code);
        return b;
    }
    if (!zoneOk) return o.intl ? "INTERNATIONAL: NEEDS A STAND WHOSE GATE IS IN AN INTERNATIONAL ZONE" : "DOMESTIC: EVERY STAND THAT FITS HAS ITS GATE IN AN INTERNATIONAL ZONE";
    if (!linked) return "THE STAND THAT FITS HAS NO TAXI PATH";
    float longest = 0;
    for (size_t ri = 0; ri < ap->runways.size(); ri++)
        if (runwayUsable((int)ri)) longest = std::max(longest, ap->runways[ri].length());
    if (longest <= 0) return "NO RUNWAY IS CONNECTED TO THE STANDS";
    if (longest < ac->rwy) {
        snprintf(b, sizeof b, "RUNWAY TOO SHORT - NEEDS %d M", (int)ac->rwy);
        return b;
    }
    if (conflicts) {
        // plan one whole day with this contract added and count its flights that find no stand
        struct Slot { double a, d; int offer; };
        std::vector<Slot> slots;
        for (size_t j = 0; j < offers.size(); j++) {
            if (!offers[j].active && (int)j != i) continue;
            for (int k = 0; k < offers[j].perDay; k++) {
                double a = offerSlotMinute(offers[j], (int)j, k) * 60;
                slots.push_back({a, a + offers[j].stayMin * 60.0, (int)j});
            }
        }
        std::sort(slots.begin(), slots.end(), [](const Slot& x, const Slot& y) { return x.a < y.a; });
        std::vector<std::vector<Slot>> busy(ap->stands.size());
        double before = opt[OT_BUFBEFORE] * 60.0, after = opt[OT_BUFAFTER] * 60.0;
        for (auto& sl : slots) {
            const Offer& oj = offers[sl.offer];
            const AircraftInfo* aj = aircraftById(oj.type);
            int best = -1;
            float bs = 1e18f;
            for (size_t si = 0; aj && si < ap->stands.size(); si++) {
                const Stand& s = ap->stands[si];
                if (standNode[si] < 0 || !standFits(s, aj, &oj)) continue;
                bool clash = false;
                for (auto& u : busy[si]) if (sl.a - before < u.d + after && u.a - before < sl.d + after) { clash = true; break; }
                if (clash) continue;
                float sc = standScore(s, oj.want);
                if (sc < bs) { bs = sc; best = (int)si; }
            }
            if (best >= 0) {
                busy[best].push_back(sl);
                if (sl.offer == i && downgrades && ap->stands[best].cls() > oj.want) (*downgrades)++;
            } else if (sl.offer == i) (*conflicts)++;
        }
    }
    return "";
}

void Sim::setOffer(int i, bool on) {
    if (i < 0 || i >= (int)offers.size() || offers[i].active == on) return;
    offers[i].active = on;
    starterDone = true;
    // flights that have not called in yet are planned again
    flights.erase(std::remove_if(flights.begin(), flights.end(), [](const Flight& f) {
        return f.ph == Phase::Scheduled && f.offer >= 0;
    }), flights.end());
    if (ap && plannedDay >= 0) planDay((int)(now / 86400), false);
    saveState();
}

// ---------------------------------------------------------------- general aviation

bool Sim::gaSetup(Flight& f, const Stand& s) {
    static const char* types[] = {"BE20", "C25B", "DHC6"};
    int start = (int)(rnd() % 3);
    f.ac = nullptr;
    for (int k = 0; k < 3 && !f.ac; k++) {
        const AircraftInfo* ac = aircraftById(types[(start + k) % 3]);
        if (ac && ac->span <= s.width - 0.1f && ac->L <= s.length - 1.0f) f.ac = ac;
    }
    if (!f.ac) return false;
    f.airline = -1;
    f.offer = -1;
    f.livery = (int)(rnd() % 8);
    char b[16];
    snprintf(b, sizeof b, "TC-%c%c%c", 'A' + (int)(rnd() % 26), 'A' + (int)(rnd() % 26), 'A' + (int)(rnd() % 26));
    f.call = b;
    return true;
}

// Private aircraft call in on their own; they come when a general-aviation stand is free.
void Sim::spawnGA() {
    for (size_t si = 0; si < ap->stands.size(); si++) {
        const Stand& s = ap->stands[si];
        if (s.use != 1 || standNode[si] < 0) continue;
        bool taken = false;
        for (auto& g : flights) if (g.stand == s.id && g.ph < Phase::Pushback) taken = true;
        if (taken || frand() > 0.45f) continue;
        Flight f;
        if (!gaSetup(f, s)) continue;
        f.id = nextFlight++;
        f.stand = s.id;
        f.sta = now + 460 + frand() * 240;
        f.sdt = f.sta + 1500 + frand() * 3000;
        flights.push_back(f);
        return;
    }
}

// ---------------------------------------------------------------- vehicles

void Sim::buildVehicles() {
    vehicles.clear();
    bool have[V_KINDS] = {false, false, false, false, false};
    auto addV = [&](int kind, Vec2 home, float rot, int local) {
        SimVehicle v;
        v.kind = kind;
        v.home = v.pos = home;
        v.homeRot = v.rot = v.finalRot = rot;
        v.localStand = local;
        for (int c = 0; c < 3; c++) {
            v.cart[c] = home - dirOf(rot) * (3.6f + 3.4f * c);
            v.cartRot[c] = rot;
        }
        vehicles.push_back(v);
        have[kind] = true;
    };
    for (auto& vp : ap->vparks) {
        std::vector<Vec2> slots;
        float rot = 0;
        bool gse = vp.kind == VP_GSE;
        baySlots(vp, gse ? 13.0f : vp.kind == VP_FUEL ? 9.6f : 13.0f, gse ? 3.6f : 4.4f, gse ? 18 : vp.kind == VP_FUEL ? 6 : 4, slots, rot);
        for (size_t k = 0; k < slots.size(); k++) {
            int kind = vp.kind == VP_FUEL ? V_FUEL : vp.kind == VP_BUS ? V_BUS : k % 3 == 0 ? V_TUG : k % 3 == 1 ? V_BAGS : V_STAIRS;
            addV(kind, gse ? slots[k] + dirOf(rot) * 4.0f : slots[k], rot, -1);
        }
    }
    // an airport without a vehicle park keeps the equipment next to each stand
    bool parkHas[V_KINDS];
    for (int k = 0; k < V_KINDS; k++) parkHas[k] = have[k];
    for (size_t si = 0; si < ap->stands.size(); si++) {
        const Stand& s = ap->stands[si];
        int slot = 0;
        for (int kind : {V_TUG, V_BAGS, V_STAIRS, V_FUEL, V_BUS}) {
            if (parkHas[kind]) continue;
            if (kind == V_STAIRS && s.boarding != Boarding::StairCar && s.boarding != Boarding::Bus) continue;
            if (kind == V_BUS && s.boarding != Boarding::Bus) continue;
            Vec2 home = s.pos - s.side() * (s.width * 0.5f + 5.0f + 3.8f * slot++) + s.nose() * (s.length * 0.5f - 6.0f);
            addV(kind, home, s.rot, (int)si);
        }
    }
}

int Sim::vehiclesFree(int kind) const {
    int n = 0;
    for (auto& v : vehicles) if (v.kind == kind && v.flight < 0 && v.pauseIdx < 0) n++;
    return n;
}

// Where a vehicle stands to do its job at an aircraft, and how it drives in from the edge of the stand.
void Sim::jobPath(const Flight& f, int kind, std::vector<Vec2>& via, float& rot) const {
    const Stand& s = ap->stands[standIndex(f.stand)];
    const AircraftInfo* ac = f.ac;
    Vec2 n = s.nose(), sd = s.side();
    float fwd, side, sill;
    aircraftDoor(ac, fwd, side, sill);
    Vec2 door = s.pos + n * fwd + sd * side;
    float hl = s.length * 0.5f, hw = s.width * 0.5f, run = std::max(3.0f, sill * 1.5f);
    via.clear();
    switch (kind) {
        case V_STAIRS:   // from the left, straight at the door
            via = {s.pos + n * fwd + sd * (hw + 4.5f), door + sd * (run - 0.2f)};
            rot = atan2f(-sd.y, -sd.x);
            break;
        case V_BUS: {    // beside the foot of the stairs, facing the way the aircraft faces
            Vec2 svc = door + sd * (run + 7.0f) + n * 4.0f;
            via = {svc - n * 9.0f + sd * (hw + 4.5f - dot(svc - s.pos, sd)), svc - n * 9.0f, svc};
            rot = s.rot;
            break;
        }
        case V_FUEL: {   // behind the right wing, driven in from the back of the stand
            Vec2 svc = s.pos - sd * (ac->W * 0.5f + 6.0f) - n * (ac->L * 0.30f);
            via = {s.pos - sd * (ac->W * 0.5f + 6.0f) - n * (hl + 4.5f), svc};
            rot = s.rot;
            break;
        }
        case V_BAGS: {   // along the right side of the nose to the forward hold
            float lat = ac->W * 0.5f + 3.5f, stn = ac->L * 0.22f;
            via = {s.pos - sd * (hw + 4.5f) + n * (hl - 1.0f), s.pos - sd * lat + n * std::min(hl - 1.0f, stn + 14.0f), s.pos - sd * lat + n * stn};
            rot = s.rot + kPi;
            break;
        }
        default: {       // the tug couples to the nose gear
            Vec2 svc = s.pos + n * (ac->L * 0.5f + 3.4f);
            via = {svc - sd * (hw + 4.5f), svc};
            rot = s.rot + kPi;
            break;
        }
    }
}

void Sim::sendVeh(int vi, const std::vector<Vec2>& via, float finalRot) {
    SimVehicle& v = vehicles[vi];
    std::vector<Vec2> p = {v.pos};
    apronRoute(*ap, v.pos, via.front(), p);
    for (size_t k = 1; k < via.size(); k++) p.push_back(via[k]);
    v.exitPath.assign(via.rbegin(), via.rend());
    v.finalRot = finalRot;
    v.pauseIdx = -1;
    v.atPause = false;
    v.revUntil = 0;
    v.state = 1;
    setPath(v, p);
}

// Takes the nearest free vehicle of a kind and sends it to the aircraft. -1 = none free.
int Sim::acquire(int kind, Flight& f) {
    int si = standIndex(f.stand);
    if (si < 0) return -1;
    int out = 0;
    for (auto& v : vehicles) if (v.flight >= 0 || v.state != 0) out++;
    if (out >= hired[SR_DRIVER]) return -1;   // nobody left to drive it
    std::vector<Vec2> via;
    float rot = 0;
    jobPath(f, kind, via, rot);
    int best = -1;
    float bd = 1e18f;
    for (size_t i = 0; i < vehicles.size(); i++) {
        const SimVehicle& v = vehicles[i];
        if (v.kind != kind || v.flight >= 0 || v.pauseIdx >= 0) continue;
        if (v.localStand >= 0 && v.localStand != si) continue;
        float d = dist(v.pos, via[0]);
        if (d < bd) { bd = d; best = (int)i; }
    }
    if (best < 0) return -1;
    float fwd, side, sill;
    aircraftDoor(f.ac, fwd, side, sill);
    vehicles[best].flight = f.id;
    vehicles[best].sill = sill;
    sendVeh(best, via, rot);
    return best;
}

// The job is done: back out of the stand the way it came and drive home.
void Sim::releaseVeh(int& vi) {
    if (vi < 0) return;
    SimVehicle& v = vehicles[vi];
    vi = -1;
    v.flight = -1;
    v.attached = false;
    if (v.state == 0) return;
    std::vector<Vec2> p = {v.pos};
    v.revUntil = 0;
    if (v.state == 2 && v.exitPath.size() > 1) {
        for (size_t k = 1; k < v.exitPath.size(); k++) p.push_back(v.exitPath[k]);
        v.revUntil = dist(p[0], p[1]);
    }
    apronRoute(*ap, p.back(), v.home, p);
    v.exitPath.clear();
    v.state = 3;
    v.finalRot = v.homeRot;
    v.pauseIdx = -1;
    v.atPause = false;
    setPath(v, p);
}

// The apron bus calls at the terminal's bus gate: before it comes to the stand (departing
// passengers) or after it leaves it (arriving passengers), then it carries on.
void Sim::busRun(int vi, const Flight& f, bool toStand) {
    SimVehicle& v = vehicles[vi];
    const Stand& s = ap->stands[standIndex(f.stand)];
    Door d = standDoorOf(*ap, s);
    Vec2 stop = d.pos + d.out * 6.0f;
    std::vector<Vec2> p = {v.pos};
    v.pauseIdx = -1;
    v.atPause = false;
    v.revUntil = 0;
    if (toStand) {
        std::vector<Vec2> via;
        float rot = 0;
        jobPath(f, V_BUS, via, rot);
        if (d.ok) {
            apronRoute(*ap, p.back(), stop, p);
            v.pauseIdx = (int)p.size() - 1;
            v.pause = 70;
        }
        apronRoute(*ap, p.back(), via[0], p);
        for (size_t k = 1; k < via.size(); k++) p.push_back(via[k]);
        v.exitPath.assign(via.rbegin(), via.rend());
        v.finalRot = rot;
        v.state = 1;
    } else {
        for (size_t k = 1; k < v.exitPath.size(); k++) p.push_back(v.exitPath[k]);
        if (p.size() > 1) v.revUntil = dist(p[0], p[1]);
        if (d.ok) {
            apronRoute(*ap, p.back(), stop, p);
            v.pauseIdx = (int)p.size() - 1;
            v.pause = 45;
        }
        apronRoute(*ap, p.back(), v.home, p);
        v.exitPath.clear();
        v.finalRot = v.homeRot;
        v.state = 3;
    }
    setPath(v, p);
    if (v.pauseIdx <= 0) v.pauseIdx = -1;
}

void Sim::updVehicle(SimVehicle& v, float h) {
    auto trail = [&](Vec2 moved, bool rigid) {
        if (v.kind != V_BAGS) return;
        Vec2 lead = v.pos - dirOf(v.rot) * 0.4f;
        for (int c = 0; c < 3; c++) {
            if (rigid) v.cart[c] += moved;
            else {
                Vec2 d = v.cart[c] - lead;
                float l = len(d);
                float gap = c == 0 ? 3.2f : 3.4f;
                v.cart[c] = lead + (l > 1e-3f ? d / l : dirOf(v.rot) * -1.0f) * gap;
            }
            Vec2 to = lead - v.cart[c];
            if (len(to) > 0.05f) v.cartRot[c] = atan2f(to.y, to.x);
            lead = v.cart[c];
        }
    };
    v.working = v.state == 1 || v.state == 3 || v.attached;
    if (v.attached) { trail({0, 0}, false); return; }
    if (v.state == 0 || v.state == 2) {
        float dr = angDiff(v.finalRot, v.rot);
        v.rot += clampf(dr, -1.4f * h, 1.4f * h);
        v.v = 0;
        return;
    }
    if (v.atPause) {
        v.pause -= h;
        v.v = 0;
        if (v.pause <= 0) { v.atPause = false; v.pauseIdx = -1; }
        return;
    }
    if (v.path.size() < 2) { v.state = v.state == 1 ? 2 : 0; return; }
    float total = v.cum.back();
    float stopS = v.pauseIdx >= 0 && v.pauseIdx < (int)v.cum.size() ? v.cum[v.pauseIdx] : total;
    float remaining = stopS - v.s;
    bool rev = v.s < v.revUntil - 0.05f;
    Vec2 ahead = polyAt(v.path, v.cum, std::min(total, v.s + 2.5f));
    Vec2 dv = ahead - v.pos;
    float dr = 0;
    if (len(dv) > 0.2f) {
        float want = atan2f(dv.y, dv.x) + (rev ? kPi : 0.0f);
        dr = angDiff(want, v.rot);
        v.rot += clampf(dr, -1.5f * h, 1.5f * h);
    }
    float vmax = v.kind == V_BUS ? 9.0f : v.kind == V_FUEL ? 7.0f : v.kind == V_STAIRS ? 5.5f : 8.0f;
    if (rev) vmax = 2.5f;
    if (fabsf(dr) > 0.9f) vmax = 0;
    else if (fabsf(dr) > 0.3f) vmax = std::min(vmax, 2.5f);
    // aircraft have the right of way
    Vec2 look = polyAt(v.path, v.cum, std::min(total, v.s + 14.0f));
    for (auto& g : flights) {
        if (!onGround(g) || g.v < 0.3f || g.ph == Phase::Parked || g.ph == Phase::PushWait) continue;
        float R = g.ac->L * 0.5f + 9.0f;
        if (dist(v.pos, g.pose.pos) < R) continue;   // already beside it: keep going and clear
        if (dist(look, g.pose.pos) < R + 7.0f) vmax = 0;
    }
    vmax = std::min(vmax, sqrtf(2 * 1.6f * std::max(0.0f, remaining)) + 0.2f);
    v.v += clampf(vmax - v.v, -3.5f * h, 1.4f * h);
    if (v.v < 0) v.v = 0;
    Vec2 before = v.pos;
    v.s = std::min(stopS, v.s + v.v * h);
    v.pos = polyAt(v.path, v.cum, v.s);
    trail(v.pos - before, rev);
    if (stopS - v.s < 0.15f) {
        v.v = 0;
        if (v.pauseIdx >= 0) { v.atPause = true; return; }
        float fr = angDiff(v.finalRot, v.rot);
        if (fabsf(fr) > 0.04f) v.rot += clampf(fr, -1.4f * h, 1.4f * h);
        else {
            v.rot = v.finalRot;
            v.state = v.state == 1 ? 2 : 0;
            if (v.state == 0) v.pos = v.home;
        }
    }
}

// ---------------------------------------------------------------- passenger streams

int Sim::addStream(Flight& f, bool boarding, int count, double t0, float gap, int role, int part, bool open) {
    int si = standIndex(f.stand);
    if (si < 0 || (count <= 0 && !open)) return -1;
    const Stand& s = ap->stands[si];
    Mode m = modeOf(*ap, s, f);
    Door d = standDoorOf(*ap, s);
    std::vector<WP> w;
    if (part == 2) {   // between the bus at the bus gate and the door
        Vec2 busStop = d.ok ? d.pos + d.out * 6.0f : s.pos;
        w.push_back({busStop, 0.4f, -2});
        w.push_back({d.pos + d.out * 4.2f, 0, -1});
        w.push_back({d.pos + d.out * 0.6f, 0, -1});
    } else walkApron(*ap, s, f.ac, d, m, w);
    if (boarding) std::reverse(w.begin(), w.end());
    if (w.size() < 2) w = {{s.pos, 0, -2}, {s.pos + s.nose(), 0, -2}};

    Stream st;
    st.flight = f.id;
    st.role = role;
    st.open = open;
    st.seed = hashU((unsigned)f.id * 977u + (boarding ? 31u : 7u) + (unsigned)part * 131u + (unsigned)role * 17u);
    for (auto& p : w) {
        st.pts.push_back({p.p.x, p.p.y, p.h});
        st.where.push_back((signed char)p.tag);
    }
    st.cum.assign(w.size(), 0);
    for (size_t i = 1; i < w.size(); i++) {
        float dh = w[i].h - w[i - 1].h;
        st.cum[i] = st.cum[i - 1] + sqrtf(dist(w[i].p, w[i - 1].p) * dist(w[i].p, w[i - 1].p) + dh * dh);
    }
    st.start.resize(std::max(0, count));
    for (int i = 0; i < count; i++) st.start[i] = t0 + gap * (i + 0.6 * hash01(st.seed + i * 13u));
    for (size_t i = 0; i < streams.size(); i++)
        if (streams[i].flight < 0) { streams[i] = st; return (int)i; }
    streams.push_back(st);
    return (int)streams.size() - 1;
}

namespace {
// Distance walked by walker i at time t. -1 = not started. waiting = standing in the crowd.
template <class S> float walkerS(const S& st, int i, double t, bool& waiting) {
    waiting = false;
    double t0 = st.start[i];
    if (t < t0) return -1;
    if (st.holdS < 0) return (float)((t - t0) * st.speed);
    double tArr = t0 + st.holdS / st.speed;
    if (t < tArr) return (float)((t - t0) * st.speed);
    if (st.holdUntil < 0) { waiting = true; return st.holdS; }
    double rel = std::max(tArr, st.holdUntil + (double)i * st.gap2);
    if (t < rel) { waiting = true; return st.holdS; }
    return st.holdS + (float)((t - rel) * st.speed);
}
}  // namespace

int Sim::streamCount(int si, bool finished) const {
    if (si < 0 || si >= (int)streams.size()) return 0;
    const Stream& st = streams[si];
    if (st.cum.empty()) return 0;
    int n = 0;
    float total = st.cum.back();
    for (size_t i = 0; i < st.start.size(); i++) {
        if (now < st.start[i]) break;
        if (!finished) { n++; continue; }
        bool w;
        if (walkerS(st, (int)i, now, w) >= total) n++;
    }
    return n;
}

double Sim::streamEnd(int si) const {
    const Stream& st = streams[si];
    if (st.start.empty() || st.cum.empty()) return 0;
    int i = (int)st.start.size() - 1;
    float total = st.cum.back();
    if (st.holdS < 0) return st.start[i] + total / st.speed;
    if (st.holdUntil < 0) return 1e18;
    double tArr = st.start[i] + st.holdS / st.speed;
    return std::max(tArr, st.holdUntil + (double)i * st.gap2) + (total - st.holdS) / st.speed;
}

void Sim::killStreams(int flightId) {
    for (auto& st : streams)
        if (st.flight == flightId) {
            st.flight = -1;
            st.pts.clear();
            st.start.clear();
            st.done = true;
        }
}

void Sim::people(std::vector<SimPerson>& out) const {
    for (auto& st : streams) {
        if (st.flight < 0 || st.done || st.pts.size() < 2) continue;
        float total = st.cum.back();
        int n = (int)st.start.size();
        for (int i = 0; i < n; i++) {
            if (now < st.start[i]) break;
            bool waiting = false;
            float s = walkerS(st, i, now, waiting);
            if (s < 0 || s >= total) continue;
            unsigned seed = hashU(st.seed + (unsigned)i * 7919u);
            size_t k = 1;
            while (k + 1 < st.pts.size() && st.cum[k] < s) k++;
            int ta = st.where[k - 1], tb = st.where[k];
            int tag = (ta == -2 || tb == -2) ? -2 : (ta == -1 || tb == -1) ? -1 : std::min(ta, tb);
            Vector3 a = st.pts[k - 1], b = st.pts[k];
            float seg = st.cum[k] - st.cum[k - 1], u = seg > 1e-3f ? (s - st.cum[k - 1]) / seg : 0.0f;
            Vec2 p = {a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u};
            float hgt = a.z + (b.z - a.z) * u;
            Vec2 dv = normalize(Vec2{b.x - a.x, b.y - a.y});
            p += perp(dv) * ((hash01(seed) - 0.5f) * (fabsf(b.z - a.z) > 0.3f ? 0.7f : 1.7f));
            SimPerson sp;
            sp.rot = atan2f(dv.y, dv.x);
            sp.walking = true;
            if (tag == -2) continue;
            sp.pos = p;
            sp.h = hgt;
            sp.floor = tag;
            sp.seed = seed;
            sp.phase = s * 4.4f + (float)(seed % 7);
            sp.role = st.role < 0 ? (seed % 6 == 0 ? R_BUSINESS : R_PAX) : st.role == R_CREW ? (i < 2 ? R_PILOT : R_CREW) : st.role;
            out.push_back(sp);
        }
    }
    paxPeople(out);
    // the ramp crew
    for (auto& f : flights) {
        int si = standIndex(f.stand);
        if (si < 0 || !f.ac) continue;
        const Stand& s = ap->stands[si];
        Vec2 n = s.nose(), sd = s.side();
        float L = f.ac->L, W = f.ac->W;
        auto add = [&](Vec2 p, float rot, int role, bool walking, int gesture, unsigned k) {
            SimPerson sp;
            sp.pos = p;
            sp.rot = rot;
            sp.role = role;
            sp.walking = walking;
            sp.gesture = gesture;
            sp.seed = hashU((unsigned)f.id * 131u + k);
            sp.phase = (float)now * 5.5f + k;
            out.push_back(sp);
        };
        bool parked = f.ph == Phase::Parked || f.ph == Phase::PushWait;
        if ((f.ph == Phase::TaxiIn && dist(f.pose.pos, s.pos) < 170) || (f.ph == Phase::Parked && now - f.tPark < 12))
            add(s.pos + n * (L * 0.5f + 7.0f), s.rot + kPi, R_RAMP, false, 1, 1);      // the marshaller with the wands
        if (parked) {
            add(s.pos + n * (L * 0.5f - 3.0f) + sd * (W * 0.5f + 5.0f), s.rot - 2.2f, R_RAMP, false, 0, 2);   // the ramp agent
            if (f.vBags >= 0 && vehicles[f.vBags].state == 2 && (f.bagOff < 1 || (f.bagOn > 0 && f.bagOn < 1))) {
                Vec2 hold = s.pos - sd * (W * 0.5f + 0.9f) + n * (L * 0.22f - 1.5f);
                for (int k = 0; k < 2; k++) {
                    Vec2 cart = vehicles[f.vBags].cart[k] + sd * 1.3f;
                    float ph = (float)fmod(now * 0.16 + k * 0.5, 1.0), u = ph < 0.5f ? ph * 2 : 2 - ph * 2;
                    Vec2 d = cart - hold;
                    add(lerp(hold, cart, u), atan2f(d.y, d.x) + (ph < 0.5f ? 0.0f : kPi), R_RAMP, true, 0, 3 + k);
                }
            }
            if (f.vFuel >= 0 && vehicles[f.vFuel].state == 2 && f.fuel < 1)
                add(vehicles[f.vFuel].pos + sd * 2.6f + n * 3.0f, s.rot + kPi * 0.5f, R_FUEL, false, 0, 5);
        }
        if (f.ph == Phase::Pushback) {
            Vec2 fn = dirOf(f.pose.rot), fs = perp(fn);
            for (float sg : {-1.0f, 1.0f})
                add(f.pose.pos + fs * (sg * (f.ac->span * 0.5f + 1.5f)) - fn * 2.0f, f.pose.rot + kPi, R_RAMP, f.v > 0.2f, 0, sg > 0 ? 6 : 7);
            add(f.pose.pos + fn * (L * 0.5f + 1.0f) + fs * 3.5f, f.pose.rot + kPi, R_RAMP, f.v > 0.2f, 0, 8);
        }
    }
}

// ---------------------------------------------------------------- the turnaround

void Sim::updParked(Flight& f, float h) {
    int si = standIndex(f.stand);
    if (si < 0) { f.ph = Phase::Cancelled; f.tPhase = now; return; }
    const Stand& st = ap->stands[si];
    const AircraftInfo* ac = f.ac;
    const int seats = ac->seats;
    bool tick = (int)now != (int)(now - h);
    Mode m = modeOf(*ap, st, f);
    // a ramp team takes the aircraft over; without one nothing starts
    if (!f.ramp) {
        if (m.ga || 2 * (teamsBusy(false) + 1) <= hired[SR_RAMP]) { f.ramp = true; f.tSvc = now; }
        else {
            f.status = "ON STAND - NOBODY TO HANDLE IT";
            setWait(f, "NO FREE RAMP TEAM (HR: HIRE RAMP AGENTS)");
            if (tick) today().teamWait[0] += 1.0 / 60;
            return;
        }
    }
    double since = now - f.tSvc;
    std::string need;
    auto lack = [&](int kind) {   // no vehicle (or nobody to drive one): say so and count the waiting time
        if (tick) today().vehWait[kind] += 1.0 / 60;
        return lackOf(kind);
    };
    if (f.tBoardPlan == 0) {
        paxGate(f);
        f.tBoardPlan = f.sdt - (seats * paxBoardSecs(f) + 360);
        if (m.bus) {   // by bus it takes longer: the drive out to the stand, then up the stairs one by one
            const TermItem* g = ap->gateOfStand(st);
            f.tBoardPlan -= seats * 3.3 + 60 + (g ? dist(g->pos, st.pos) / 8.0 : 60.0);
        }
        if (f.deb < seats) f.debTotal = seats;
    }
    // Passengers that are followed through the terminal come to the gate on their own feet and
    // are let through by the gate agents; the others (private aircraft, stands without a gate)
    // simply appear at the wall.
    const bool agents = f.gateItem >= 0 && !m.ga;
    const int booked = agents && f.paxInit ? f.paxDep - f.paxMissed : seats;
    float bagDur = 60 + seats * 1.1f, fuelDur = 150 + seats * 1.2f;

    // 1. the way off the aircraft: bridge, stair truck, or the aircraft's own stairs
    if (!f.doorsClosed) {
        if (m.jet) {
            if (since > 8) f.bridge = std::min(1.0f, f.bridge + h / 40.0f);
            f.connected = f.bridge >= 1;
            if (!f.connected) need = "JETWAY IS DOCKING";
        } else if (m.ownStairs) f.connected = since > 30;
        else {
            if (f.vStairs < 0 && tick) f.vStairs = acquire(V_STAIRS, f);
            f.connected = f.vStairs >= 0 && vehicles[f.vStairs].state == 2;
            if (f.vStairs < 0) need = lack(V_STAIRS);
            else if (!f.connected) need = "STAIR TRUCK ON ITS WAY";
        }
    }

    // 2. passengers off (bus stands: into the apron bus). At the terminal door they become
    //    passengers of the terminal (sim_pax.cpp).
    if (f.deb < seats) {
        bool busReady = true;
        if (m.bus) {
            if (f.vBus < 0 && tick) f.vBus = acquire(V_BUS, f);
            busReady = f.vBus >= 0 && vehicles[f.vBus].state == 2;
            if (need.empty() && f.vBus < 0) need = lack(V_BUS);
            else if (need.empty() && !busReady) need = "APRON BUS ON ITS WAY";
        }
        if (f.streamDeb < 0 && f.connected && busReady && since > 20) {
            float gap = m.jet ? 2.2f : 2.9f;
            f.streamDeb = addStream(f, false, seats, now + 12, gap, -1, m.bus ? 1 : 0);
            if (!m.bus) { f.streamTerm = f.streamDeb; f.debSpawned = 0; }
            double last = now + 12 + gap * seats;
            if (!m.ga && !m.bus) addStream(f, false, 6, last + 50, 4.0f, R_CREW, 0);
            f.crewOff = true;
            f.tDebEnd = last + (m.ga ? 25 : 95);
        }
        if (f.streamDeb >= 0) f.deb = (float)std::min(seats, streamCount(f.streamDeb, false));
    }
    bool debDone = f.deb >= seats && now >= f.tDebEnd;
    if (m.bus && f.debTotal > 0 && debDone && f.vBus >= 0 && !f.busOut && !f.brdOpen) {
        busRun(f.vBus, f, false);
        f.busOut = true;
    }
    if (f.busOut && !f.busAway && f.vBus >= 0 && (vehicles[f.vBus].atPause || vehicles[f.vBus].state == 0)) {
        // the bus is at the terminal: its passengers walk in through the bus gate
        f.busAway = true;
        f.streamDeb = addStream(f, false, seats, now + 4, 0.9f, -1, 2);
        f.streamTerm = f.streamDeb;
        f.debSpawned = 0;
        vehicles[f.vBus].flight = -1;
        f.vBus = -1;
    }

    // 3. baggage off, to the reclaim belt
    if (f.bagOff < 1) {
        if (m.small) f.bagOff = 1;
        else {
            if (f.vBags < 0 && tick) f.vBags = acquire(V_BAGS, f);
            if (f.vBags >= 0 && vehicles[f.vBags].state == 2) {
                f.bagOff = std::min(1.0f, f.bagOff + h / bagDur);
                if (f.bagOff >= 1) releaseVeh(f.vBags);
            } else if (need.empty() && f.vBags < 0) need = lack(V_BAGS);
        }
    }
    if (f.bagOff >= 1 && !f.bagsOut) {
        f.bagsOut = true;
        f.tBags = now + (m.small ? 60 : 150);
    }

    // 4. fuel
    if (f.fuel < 1 && since > 45) {
        if (f.vFuel < 0 && tick) f.vFuel = acquire(V_FUEL, f);
        if (f.vFuel >= 0 && vehicles[f.vFuel].state == 2) {
            f.fuel = std::min(1.0f, f.fuel + h / fuelDur);
            if (f.fuel >= 1) releaseVeh(f.vFuel);
        } else if (need.empty() && f.vFuel < 0 && now > f.tBoardPlan) need = lack(V_FUEL);
    }

    // 5. cabin cleaning once everybody is off
    if (debDone && f.clean < 1) {
        if (!f.cleanTeam && (m.ga || 2 * (teamsBusy(true) + 1) <= hired[SR_CLEANER])) f.cleanTeam = true;
        if (f.cleanTeam) {
            f.clean = std::min(1.0f, f.clean + h / (120 + seats * 0.5f));
            if (f.clean >= 1) f.cleanTeam = false;
        } else {
            if (need.empty()) need = "NO FREE CLEANING TEAM (HR: HIRE CLEANERS)";
            if (tick) today().teamWait[1] += 1.0 / 60;
        }
    }

    // 6. the new crew goes aboard
    if (!f.crewOn && !f.brdOpen && now >= std::max(f.tBoardPlan - 420, f.tDebEnd + 30)) {
        if (!m.ga && !m.bus) addStream(f, true, 6, now, 4.0f, R_CREW, 0);
        f.crewOn = true;
    }

    // 7. boarding: the gate opens, the gate agents let the passengers through one by one
    if (!f.brdOpen && now >= f.tBoardPlan && debDone && f.clean >= 1 && f.connected) {
        f.brdOpen = true;
        f.tBoard = now;
        if (agents) f.streamGate = addStream(f, true, 0, now, 1, -1, m.bus ? 2 : 0, true);
        if (!m.bus) f.streamBrd = agents ? f.streamGate : addStream(f, true, seats, now + 5, 3.3f, -1, 0);
    }
    if (f.brdOpen && m.bus && !f.busIn) {
        if (f.vBus < 0 && tick) {
            f.vBus = acquire(V_BUS, f);
            if (f.vBus >= 0) busRun(f.vBus, f, true);
        }
        if (f.vBus < 0) { if (need.empty()) need = lack(V_BUS); }
        else {
            SimVehicle& bus = vehicles[f.vBus];
            if (agents && bus.atPause) {
                // the bus waits at the bus gate until everybody is through the gate and aboard
                f.gateOpen = true;
                bool all = f.paxInit && f.paxGate >= booked && (f.streamGate < 0 || streamCount(f.streamGate, true) >= f.paxGate);
                bus.pause = all ? std::min(bus.pause, 6.0f) : 600.0f;
            }
            if (bus.state == 2) {
                f.busIn = true;
                f.gateOpen = false;
                f.streamBrd = addStream(f, true, agents ? f.paxGate - f.paxPre : seats, now + 8, 3.3f, -1, 1);
            } else if (need.empty() && !bus.atPause) need = "APRON BUS ON ITS WAY TO THE BUS GATE";
        }
    }
    if (!m.bus) f.gateOpen = agents && f.brdOpen && !f.doorsClosed;
    if (f.brdOpen && (!m.bus || f.busIn)) f.brd = (float)std::min(seats, f.paxPre + (f.streamBrd >= 0 ? streamCount(f.streamBrd, true) : 0));
    bool aboard = (!agents || f.paxInit) && f.brd >= booked && (!m.bus || f.busIn || booked == 0);
    if (m.bus && f.busIn && aboard && f.vBus >= 0) releaseVeh(f.vBus);

    // 8. baggage on
    if (f.bagOn < 1) {
        if (m.small) { if (f.brdOpen) f.bagOn = 1; }
        else if (f.bagOff >= 1 && now >= f.tBoardPlan - 240) {
            if (f.vBags < 0 && tick) f.vBags = acquire(V_BAGS, f);
            if (f.vBags >= 0 && vehicles[f.vBags].state == 2) {
                f.bagOn = std::min(1.0f, f.bagOn + h / bagDur);
                if (f.bagOn >= 1) releaseVeh(f.vBags);
            } else if (need.empty() && f.vBags < 0) need = lack(V_BAGS);
        }
    }

    // 9. the pushback tug is called seven minutes before departure
    if (f.vTug < 0 && f.brdOpen && now >= f.sdt - 420 && tick) f.vTug = acquire(V_TUG, f);

    // 10. doors closed, stairs away, bridge back
    bool loaded = f.brdOpen && aboard && f.bagOn >= 1 && f.fuel >= 1;
    if (!f.doorsClosed && loaded && now >= f.sdt - 240) {
        f.doorsClosed = true;
        f.connected = false;
        f.gateOpen = false;
        f.tReady = now;
        if (f.streamGate >= 0) streams[f.streamGate].open = false;
        if (f.vStairs >= 0) releaseVeh(f.vStairs);
        if (f.vBus >= 0) releaseVeh(f.vBus);
    }
    if (f.doorsClosed) {
        if (m.jet) f.bridge = std::max(0.0f, f.bridge - h / 30.0f);
        if ((!m.jet || f.bridge <= 0) && now >= f.tReady + 40 && now >= f.sdt - 90) {
            f.ph = Phase::PushWait;
            f.tPhase = now;
            f.wait.clear();
            return;
        }
    }

    char b[96];
    if (f.doorsClosed) f.status = m.jet && f.bridge > 0 ? "DOORS CLOSED - JETWAY RETRACTING" : "DOORS CLOSED - READY AT " + hhmm(f.sdt - 90);
    else if (f.deb < seats) {
        snprintf(b, sizeof b, "DEBOARDING %d/%d", (int)f.deb, seats);
        f.status = f.streamDeb >= 0 ? b : "ON STAND - ENGINES OFF";
    } else if (!f.brdOpen) {
        if (!debDone) f.status = "CREW LEAVING THE AIRCRAFT";
        else if (f.clean < 1) f.status = "CABIN CLEANING";
        else f.status = "READY - BOARDING AT " + hhmm(f.tBoardPlan);
    } else if (!aboard) {
        snprintf(b, sizeof b, "BOARDING %d/%d", (int)f.brd, booked);
        f.status = b;
        if (agents && need.empty() && now > f.sdt - 240 && f.paxGate < booked) need = "PASSENGERS STILL ON THEIR WAY TO THE GATE";
    } else if (f.bagOn < 1) f.status = "BOARDED - LOADING BAGGAGE";
    else if (f.fuel < 1) f.status = "BOARDED - FUELLING";
    else f.status = "BOARDED - DOORS CLOSE AT " + hhmm(f.sdt - 240);
    if (need.empty() && aboard && f.brdOpen && f.fuel < 1 && f.vFuel < 0) need = lack(V_FUEL);
    if (need.empty()) f.wait.clear();
    else setWait(f, need);
}

// ---------------------------------------------------------------- text

std::string Sim::dump() const {
    std::string out;
    char b[400];
    snprintf(b, sizeof b, "%s  %s  WIND %03d/%d  MONEY %.0f  HANDLED %d  GO-AROUNDS %d  DIVERTED %d\n", clockText().c_str(),
             runwayName().c_str(), (int)windDir, (int)(windSpd * 1.944f), money, handled, goArounds, diverted);
    out += b;
    for (auto& f : flights) {
        if (f.ph == Phase::Scheduled || f.ph == Phase::Done) continue;
        int si = standIndex(f.stand);
        snprintf(b, sizeof b, "%-7s %-5s %-10s STD %-4s %s-%s  %-44s | %-40s | %s%s%s\n", f.call.c_str(), f.ac->id, phaseName(f.ph),
                 si >= 0 ? ap->stands[si].name.c_str() : "-", hhmm(f.sta).c_str(), hhmm(f.sdt).c_str(), f.status.c_str(),
                 f.wait.c_str(), f.plan.c_str(), f.note.empty() ? "" : "  ## ", f.note.c_str());
        out += b;
    }
    int idle[V_KINDS] = {0, 0, 0, 0, 0}, all[V_KINDS] = {0, 0, 0, 0, 0};
    for (auto& v : vehicles) { all[v.kind]++; if (v.flight < 0 && v.state == 0) idle[v.kind]++; }
    snprintf(b, sizeof b, "VEHICLES AT HOME  STAIRS %d/%d  BUS %d/%d  FUEL %d/%d  BAGGAGE %d/%d  TUG %d/%d\n", idle[0], all[0], idle[1], all[1],
             idle[2], all[2], idle[3], all[3], idle[4], all[4]);
    out += b;
    out += paxDump();
    return out;
}

const char* const* simRules(int& count) {
    static const char* const lines[] = {
        "# 1  THE SCHEDULE PLANNER",
        "A SIGNED CONTRACT GIVES SO MANY ROTATIONS A DAY, SPREAD EVENLY BETWEEN ITS FIRST AND LAST SLOT.",
        "EVERY FLIGHT GETS A STAND WHEN THE DAY IS PLANNED: A STAND OF THE RIGHT USE (AIRLINE OR GENERAL",
        "  AVIATION) THAT FITS WINGSPAN AND LENGTH AND IS FREE FROM 8 MIN BEFORE THE ARRIVAL TO 10 MIN AFTER",
        "  THE DEPARTURE (COO > TIMES). FIRST CHOICE IS THE CLASS THE AIRLINE ASKED FOR (SEE 8), THEN A",
        "  BETTER CLASS, AND ONLY THEN A WORSE ONE - THAT COSTS A COMPENSATION.",
        "A CONTRACT IS REFUSED WHEN NO STAND FITS THE TYPE OR NO CONNECTED RUNWAY IS LONG ENOUGH.",
        "OPERATIONS START WITH EVERY STAND OCCUPIED. EVERY FLIGHT ARRIVES AND LEAVES WITH A FULL CABIN.",
        "PRIVATE AIRCRAFT CALL IN ON THEIR OWN WHEN A GENERAL-AVIATION STAND IS FREE.",
        "# 2  ARRIVAL - WHAT AN INBOUND AIRCRAFT WAITS FOR",
        "7 MIN BEFORE ITS SLOT IT ENTERS THE HOLD. IT IS CLEARED FOR THE APPROACH ONLY WHEN ALL ARE TRUE:",
        "  A  IT HAS A STAND TO GO TO (SEE 'STAND STILL OCCUPIED' BELOW)",
        "  B  75 S HAVE PASSED SINCE THE PREVIOUS APPROACH CLEARANCE (165 S IF THAT ONE MUST BACKTRACK)",
        "  C  EVERYBODY WHO USES THE RUNWAY BEFORE IT (LANDING, LINING UP, TAKING OFF) WILL HAVE LEFT IT",
        "     15 S BEFORE IT REACHES THE DECISION HEIGHT",
        "  D  AN AIRCRAFT HOLDING SHORT FOR TAKE-OFF GETS ITS GAP FIRST (NO DEPARTURE IS STARVED)",
        "  E  A TAXI ROUTE FROM A RUNWAY EXIT TO THE STAND CAN BE RESERVED (SEE 3)",
        "STAND STILL OCCUPIED WHEN THE AIRCRAFT CALLS IN? THEN, IN THIS ORDER:",
        "  1  ANOTHER STAND THAT IS FREE AND NO WORSE FOR THE AIRLINE: IT GOES THERE.",
        "  2  THE STAND WILL BE FREE WITHIN THE 'GROUND WAIT' TIME (10 MIN, COO > TIMES): IT LANDS AND HOLDS",
        "     SHORT ON A TAXI PATH NEAR THE APRON THAT NOBODY ELSE NEEDS, UNTIL THE STAND IS FREE. IF THAT",
        "     TAKES LONGER THAN THE GROUND WAIT TIME IT IS SENT TO ANY OTHER FREE STAND FROM THERE.",
        "  3  ANY OTHER FREE STAND, EVEN OF A WORSE CLASS (A REMOTE STAND INSTEAD OF A JETWAY): IT IS",
        "     SERVED THERE, THE AIRLINE GETS A COMPENSATION.",
        "  4  IT STAYS IN THE HOLD. AFTER THE GROUND WAIT TIME IN THE AIR IT MAY TAKE AN EMPTY STAND THAT",
        "     ANOTHER FLIGHT IS PLANNED ON LATER.",
        "AFTER 25 MIN IN THE HOLD (COO > TIMES) IT DIVERTS TO ANOTHER AIRPORT (PENALTY 1500).",
        "FINAL: 9 KM OUT ON A 3 DEGREE GLIDE PATH, GEAR DOWN, FULL FLAPS, AT THE APPROACH SPEED OF THE TYPE.",
        "  IN A CROSSWIND THE NOSE POINTS INTO THE WIND (CRAB) AND IS KICKED STRAIGHT IN THE FLARE.",
        "AT 55 M HEIGHT THE RUNWAY MUST BE EMPTY. IF ANY AIRCRAFT IS ON IT: GO-AROUND - FULL THRUST, GEAR UP,",
        "  STRAIGHT AHEAD OVER THE RUNWAY, ONE CIRCUIT (ABOUT 5 MIN) AND BACK TO THE HOLD FOR A NEW CLEARANCE.",
        "TOUCHDOWN: SPOILERS UP, REVERSE THRUST DOWN TO 60 KT, WHEEL BRAKES. IT LEAVES AT THE FIRST EXIT THAT",
        "  NORMAL BRAKING REACHES, ELSE BRAKES HARDER, ELSE STOPS, TURNS ROUND ON THE RUNWAY AND TAXIES BACK.",
        "THE RUNWAY IS GIVEN FREE WHEN THE AIRCRAFT IS 30 M CLEAR OF ITS EDGE.",
        "# 3  TAXI - HOW IT FINDS ITS WAY AND WHO GIVES WAY",
        "ROUTE: THE SHORTEST WAY OVER THE TAXI PATHS (DIJKSTRA). ONE-WAY PATHS ARE OBEYED, RUNWAYS ARE",
        "  AVOIDED (THEY COUNT 1.6 TIMES THEIR LENGTH), OTHER STANDS ARE NEVER DRIVEN THROUGH.",
        "NO HEAD-ON TRAFFIC: A ROUTE IS GRANTED ONLY IF NO OTHER RESERVED ROUTE USES ONE OF ITS TAXI PATHS IN",
        "  THE OPPOSITE DIRECTION. PATHS ARE GIVEN BACK ONE BY ONE AS THE AIRCRAFT PASSES THEM.",
        "JUNCTIONS: FIRST COME, FIRST SERVED. THE OTHER AIRCRAFT STOPS 24 M BEFORE THE JUNCTION.",
        "QUEUES: AN AIRCRAFT STOPS 18 M BEHIND THE ONE IN FRONT. THIS FORMS THE LINE AT THE RUNWAY.",
        "SPEED: 23 KT ON STRAIGHTS (19 KT WIDE-BODIES), 14 KT ON NARROW PATHS AND STAND LEAD-INS, 8 KT ONTO",
        "  THE STAND, SLOWER IN BENDS ACCORDING TO THEIR RADIUS. A MARSHALLER GUIDES IT ONTO THE STAND.",
        "THE APRON ITSELF IS ONE OPEN SURFACE: ONLY THE YELLOW TAXI LINES SAY WHERE AIRCRAFT MOVE.",
        "SERVICE VEHICLES DRIVE BETWEEN THE STANDS, NEVER ACROSS ONE, AND GIVE WAY TO MOVING AIRCRAFT.",
        "# 4  TURNAROUND ON THE STAND",
        "A RAMP TEAM (2 RAMP AGENTS) TAKES THE AIRCRAFT OVER. WITHOUT A FREE TEAM NOTHING STARTS (HR).",
        "JETWAY STAND: THE BRIDGE DOCKS (40 S). STAIR STAND: A STAIR TRUCK COMES. BUS STAND: STAIR TRUCK AND",
        "  APRON BUS. WALK STANDS AND SMALL AIRCRAFT USE THEIR OWN STAIRS.",
        "CLICK A PARKED AIRCRAFT: ITS PANEL LISTS EVERY SERVICE - DONE, GOING ON, NOT DUE YET, OR WAITING",
        "  (RED) WITH THE REASON. THE RED LINE IS WHAT HOLDS THE AIRCRAFT UP.",
        "PASSENGERS GET OFF AND WALK: BRIDGE OR STAIRS - GATE - AND ON THROUGH THE TERMINAL (SEE 7).",
        "A BAGGAGE TRAIN UNLOADS THE HOLD AT THE SAME TIME. THE BAGS REACH THE BELT 150 S AFTER UNLOADING,",
        "  THE PASSENGERS WAIT AT THE BELT UNTIL THEN.",
        "A FUEL TRUCK REFUELS WITH A FUELLER AT THE WING. A CLEANING TEAM (2 CLEANERS, HR) CLEANS THE CABIN",
        "  WHEN EVERYBODY IS OFF.",
        "THE CREW CHANGES: PILOTS AND CABIN CREW WALK OFF LAST AND THE NEW CREW GOES ABOARD BEFORE BOARDING.",
        "DEPARTING PASSENGERS: ENTRANCE - CHECK-IN - SECURITY - GATE LOUNGE, WHERE THEY WAIT (SEE 7).",
        "BOARDING OPENS WHEN: IT IS TIME (9.4 S PER SEAT AND GATE AGENT, + 6 MIN BEFORE DEPARTURE), THE CABIN",
        "  IS CLEAN, THE BRIDGE OR STAIRS ARE IN PLACE. THE BAGGAGE TRAIN LOADS THE HOLD MEANWHILE.",
        "  BY BUS IT OPENS EARLIER: THE BUS WAITS AT THE GROUND GATE UNTIL ALL ARE THROUGH, DRIVES OUT TO THE",
        "  STAND, AND THEN EVERYBODY CLIMBS THE STAIRS (3.3 S EACH).",
        "DOORS CLOSE WHEN EVERY PASSENGER WHO MADE IT TO THE GATE IS ABOARD, BAGS LOADED, FUELLING DONE - NOT",
        "  EARLIER THAN 4 MIN BEFORE DEPARTURE TIME. STAIRS LEAVE OR THE BRIDGE RETRACTS (30 S).",
        "VEHICLES COME FROM THE VEHICLE PARKS, EACH WITH A DRIVER (HR). IF NO VEHICLE OR NO DRIVER IS FREE",
        "  THE FLIGHT WAITS AND SAYS SO.",
        "# 5  DEPARTURE - WHAT AN OUTBOUND AIRCRAFT WAITS FOR",
        "PUSHBACK NEEDS: A TUG COUPLED TO THE NOSE GEAR, AND A TAXI ROUTE TO THE RUNWAY THAT CAN BE RESERVED",
        "  (NOBODY COMING THE OTHER WAY, NOBODY ROUTED OVER THE TAXI PATH THE TAIL IS PUSHED INTO).",
        "  AN AIRLINER THAT HAS BEEN READY FOR 6 MIN GETS ITS TURN: NO NEW ARRIVAL IS ROUTED AGAINST IT.",
        "THE TUG PUSHES IT BACK TAIL FIRST TO THE FIRST JUNCTION AND TURNS THE TAIL INTO THE OTHER PATH, SO",
        "  THE NOSE POINTS THE WAY OUT. WITHOUT A JUNCTION THE TUG TURNS IT ROUND ON THE SPOT.",
        "ENGINE START TAKES 60 S, THE TUG DRIVES HOME, WING WALKERS LEAVE.",
        "RUNWAY ENTRY: THE NEAREST ONE THAT LEAVES ENOUGH RUNWAY FOR THE TYPE (INTERSECTION TAKE-OFF),",
        "  OTHERWISE IT BACKTRACKS ON THE RUNWAY TO THE END AND TURNS ROUND.",
        "IT HOLDS SHORT OF THE RUNWAY UNTIL: THE RUNWAY IS EMPTY, AND NO LANDING AIRCRAFT WOULD ARRIVE",
        "  WITHIN THE TIME IT NEEDS TO LINE UP AND TAKE OFF (PLUS A MARGIN).",
        "NOBODY WAITS ON THE RUNWAY: LINE UP, 4 S, FULL THRUST, ROTATE AT 1.05 X APPROACH SPEED, GEAR UP.",
        "THE RUNWAY IS GIVEN FREE WHEN THE AIRCRAFT IS 45 M HIGH.",
        "# 6  RUNWAY IN USE",
        "TAKE-OFFS AND LANDINGS ARE INTO THE WIND. THE DIRECTION CHANGES ONLY WHEN ANOTHER ONE IS CLEARLY",
        "  BETTER (5 KT MORE HEADWIND) AND NO AIRCRAFT IS ON FINAL, ON THE RUNWAY OR TAXIING OUT.",
        "# 7  PASSENGERS IN THE TERMINAL",
        "EVERY PASSENGER IS ONE PERSON WHO WALKS THE SHORTEST WAY ROUND WALLS AND FURNITURE. WALLS STOP PEOPLE,",
        "  ZONES DO NOT: WHERE THE WALL ROUND THE SECURED ZONE HAS A GAP THEY WALK STRAIGHT THROUGH, UNCHECKED.",
        "  EVERY UNSCREENED PASSENGER WHO BOARDS IS A SECURITY BREACH AND COSTS 10.",
        "THEY COME 80 TO 35 MIN BEFORE DEPARTURE. 1 IN 4 HAS CHECKED IN ONLINE AND GOES STRAIGHT TO SECURITY;",
        "  OF THE OTHERS 1 IN 5 USES A SELF CHECK-IN MACHINE IF THERE IS ONE, THE REST A DESK OF THEIR FLIGHT.",
        "CLICK A PASSENGER (CUTAWAY ON) TO SEE WHAT HE OR SHE IS DOING, WHAT IS DONE, AND THE TIME IN LINES.",
        "CHECK-IN: ONE DESK = ONE AGENT. A FLIGHT'S CHECK-IN IS OPEN FROM 90 TO 30 MIN BEFORE DEPARTURE",
        "  (COO > TIMES).",
        "  AN AIRLINE'S OWN DESKS SERVE ONLY ITS FLIGHTS. OTHERWISE THE PLANNER GIVES THE FLIGHT THE ONE OR TWO",
        "  COMMON-USE LINES WITH THE LEAST WORK. THE DISPLAY OVER A DESK SHOWS THE FLIGHTS IT IS OPEN FOR.",
        "EVERY SERVICE TAKES TIME, ONE PASSENGER AT A TIME. 1 IN 10 NEEDS A CLOSER LOOK (THE TIME IN BRACKETS):",
        "  CHECK-IN 28 S (+50)    SELF CHECK-IN 34 S (+30)    BAG DROP 18 S (+20)    TICKET OFFICE 60 S (+60)",
        "  SECURITY LANE 9 S (+35, SEARCHED ASIDE WHILE THE LANE GOES ON)    PASSPORT BOOTH 12 S (+40)",
        "  E-GATE 6 S (+15)    CUSTOMS 2 S (+30)    GATE DESK 5 S PER AGENT (+18)",
        "LINES: PEOPLE JOIN THE TAIL OF THE QUEUE LINE AND MOVE UP ONE BY ONE, 0.8 M EACH. THE FIRST IN LINE",
        "  GOES TO WHICHEVER POSITION OF THAT LINE IS FREE. WHERE SEVERAL CHECKPOINTS LEAD TO THE SAME PLACE,",
        "  THEY TAKE THE ONE THAT IS QUICKEST INCLUDING THE WAIT - SO THE SHORTER LINE FILLS UP.",
        "BORDER: INTERNATIONAL FLIGHTS USE STANDS WHOSE GATE IS IN THE INTERNATIONAL ZONE. A POLICE OFFICER IN",
        "  THE PASSPORT BOOTH STAMPS EVERYONE WHO GOES IN OR COMES OUT. A GAP IN THAT WALL = BORDER BREACH.",
        "GATE LOUNGE: THEY SIT DOWN ON THE NEAREST FREE SEAT OF THEIR GATE AND STAND ONLY WHEN ALL ARE TAKEN.",
        "BOARDING: WHEN THE GATE OPENS THEY LINE UP AT THE GATE DESK; EACH AGENT (1 OR 2 A DESK) CHECKS ONE",
        "  PASSENGER AT A TIME. WHOEVER IS NOT AT THE GATE 10 MIN AFTER DEPARTURE TIME (COO > TIMES) IS LEFT",
        "  BEHIND, AND THE AIRLINE GETS 14 PER MISSING PASSENGER.",
        "ARRIVALS: GATE - PASSPORT IF INTERNATIONAL - BAGGAGE BELT INSIDE THE SECURED ZONE (7 IN 10 HAVE A",
        "  BAG) - ONE-WAY EXIT - ENTRANCE DOOR. NOBODY COMES IN THROUGH A ONE-WAY EXIT.",
        "ROOMS: A SPACE CLOSED BY WALLS, WITH A DOOR, THAT IS GIVEN A USE. SHOPS, CAFES, RESTAURANTS, DUTY FREE",
        "  AND LOUNGES ARE FITTED OUT BY THEIR TENANTS, WHO PAY RENT PER M2 EVERY DAY (SHOP 6, CAFE 8,",
        "  RESTAURANT 7, DUTY FREE 14, LOUNGE 5). OFFICES, WCS AND STAFF ROOMS ARE OUR OWN.",
        "# 8  STANDS, GATES AND WHAT THE AIRLINES PAY",
        "THERE ARE TWO KINDS OF GATE:",
        "  JETWAY GATE  ON FLOOR 1 OR 2 OF THE TERMINAL. A BRIDGE LEADS FROM IT TO ONE STAND THAT LIES WITHIN",
        "               10 M OF THE BUILDING. ONE BRIDGE MAY SERVE TWO JETWAY GATES ON DIFFERENT FLOORS: THEN",
        "               PASSENGERS BOARD FROM THE UPPER FLOOR AND ARRIVE THROUGH THE LOWER ONE.",
        "  GROUND GATE  ON THE GROUND FLOOR. PASSENGERS WALK OUT TO A STAND THAT LIES AT THE TERMINAL (WITHIN",
        "               10 M), OR AN APRON BUS TAKES THEM TO A STAND FARTHER OUT. ONE GROUND GATE MAY SERVE",
        "               SEVERAL STANDS.",
        "THAT GIVES THREE CLASSES OF STAND:",
        "  JETWAY   AT THE TERMINAL, WITH A BRIDGE.            STAND FEE 4.00 PER SEAT   UPKEEP 900 A DAY",
        "  CONTACT  AT THE TERMINAL, ON FOOT FROM A GROUND GATE.   STAND FEE 2.00 PER SEAT   UPKEEP 350 A DAY",
        "  REMOTE   OUT ON THE APRON, BY BUS FROM A GROUND GATE.   STAND FEE 0.60 PER SEAT   UPKEEP 120 A DAY",
        "EVERY CONTRACT SAYS WHICH CLASS THE AIRLINE WANTS (COO > CONTRACTS, COLUMN 'WANTS'). LOW-COST AND",
        "  REGIONAL AIRLINES ASK FOR REMOTE STANDS BECAUSE THEY ARE CHEAP.",
        "FOR EVERY VISIT THE AIRLINE PAYS: 12 PER SEAT + 3 PER MINUTE OF PLANNED STAY + THE STAND FEE AT THE",
        "  RATE OF THE CLASS IT ASKED FOR. ON A WORSE STAND IT PAYS THE CHEAPER RATE AND GETS 3 PER SEAT FOR",
        "  EVERY CLASS DOWN AS COMPENSATION. A BETTER STAND THAN ASKED FOR BRINGS NOTHING EXTRA.",
        "# 9  THE THREE OFFICES",
        "COO (KEY O) - OPERATIONS: SIGN CONTRACTS AND MOVE THEIR SLOTS; GIVE A SINGLE FLIGHT ANOTHER STAND,",
        "  ARRIVAL OR DEPARTURE TIME; SEE WHERE PASSENGERS AND AIRCRAFT WAIT AND WHAT TO DO ABOUT IT; SET THE",
        "  OPERATING TIMES (GROUND WAIT, STAND BUFFERS, CHECK-IN, LATE PASSENGERS, DIVERSION).",
        "CFO (KEY B) - FINANCE: EVERY AMOUNT IS BOOKED UNDER A HEADING. PROFIT AND LOSS FOR TODAY, YESTERDAY,",
        "  7 DAYS AND ALL TIME; DAY BY DAY; WHAT EVERY AIRLINE BROUGHT IN; THE LIST OF FEES AND PENALTIES.",
        "HR (KEY H) - STAFF: CHECK-IN AGENTS, GATE AGENTS, SECURITY OFFICERS, BORDER POLICE, RAMP AGENTS,",
        "  DRIVERS, CABIN CLEANERS. EVERYBODY HIRED IS PAID ALL DAY. A DESK, LANE OR BOOTH WITHOUT ITS PEOPLE",
        "  STAYS CLOSED, A VEHICLE WITHOUT A DRIVER STAYS PARKED, AN AIRCRAFT WITHOUT A RAMP TEAM WAITS.",
        "  WITH AUTOMATIC HIRING ON, THERE IS ONE PERSON FOR EVERY POSITION - SAFE, BUT NOT CHEAP.",
        "WAGES PER DAY: CHECK-IN 700, GATE 700, SECURITY 800, POLICE 800, RAMP 750, DRIVER 750, CLEANER 600,",
        "  AND 1500 FOR EACH OF THE THREE MANAGERS. UPKEEP: STANDS (SEE 8), 120 PER VEHICLE, 0.12 PER M2 OF",
        "  TERMINAL FLOOR.",
    };
    count = (int)(sizeof lines / sizeof lines[0]);
    return lines;
}

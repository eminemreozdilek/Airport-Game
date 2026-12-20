// sim_ground.cpp - what happens around a parked aircraft: stairs or bridge, buses, baggage, fuel,
// cleaning, boarding and the pushback tug; the service vehicles and how they drive; the passengers
// and crews walking between the aircraft and the terminal; the airline contracts; the rules text.
#include "sim.h"
#include "aircraft3d.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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

void setPath(SimVehicle& v, const std::vector<Vec2>& p, const std::vector<unsigned char>& anc = {}) {
    v.path = p;
    v.cum.assign(p.size(), 0);
    for (size_t i = 1; i < p.size(); i++) v.cum[i] = v.cum[i - 1] + dist(p[i - 1], p[i]);
    v.s = 0;
    v.anchor = anc;
    v.anchor.resize(p.size(), 1);   // without word, every point is a fixed one
    v.blocked = 0;
    v.revFrom = 1e9f;
}

float vehLength(int kind) { return kind == V_BUS ? 12.5f : kind == V_FUEL ? 9.6f : kind == V_STAIRS ? 7.2f : kind == V_BAGS ? 3.2f : 5.0f; }

// Where the vehicles stand while they work at an aircraft of this type on this stand (the same
// places jobPath() sends them to), as boxes: stairs at the door, the bus beside them, the baggage
// train at the forward hold, the fuel truck behind the right wing, the tug at the nose.
void jobSpots(const Stand& s, const AircraftInfo* ac, std::vector<GroundBox>& out, float grow) {
    Vec2 n = s.nose(), sd = s.side();
    float fwd, side, sill;
    aircraftDoor(ac, fwd, side, sill);
    Vec2 P = s.parkPos(ac->L);
    float off = dot(P - s.pos, n), run = std::max(3.0f, sill * 1.5f);
    Vec2 door = P + n * fwd + sd * side;
    out.push_back({door + sd * (run - 0.2f), sd, 3.6f + grow, 1.2f + grow});                      // stairs
    out.push_back({door + sd * (run + 7.0f) + n * kBusAhead, n, 6.25f + grow, 1.3f + grow});        // bus
    Vec2 bags = s.pos - sd * (ac->W * 0.5f + 3.5f) + n * (off + ac->L * 0.22f);
    out.push_back({bags + n * 5.4f, n, 7.0f + grow, 1.0f + grow});                                  // baggage train and carts
    out.push_back({P - sd * (ac->W * 0.5f + 6.0f) - n * (ac->L * 0.30f), n, 4.8f + grow, 1.25f + grow});   // fuel truck
    out.push_back({P + n * (ac->L * 0.5f + 3.4f), n, 2.5f + grow, 1.2f + grow});                   // tug
}

// A baggage train standing still: its carts straight behind it.
void cartsBehind(SimVehicle& v) {
    for (int c = 0; c < 3; c++) {
        v.cart[c] = v.pos - dirOf(v.rot) * (3.6f + 3.4f * c);
        v.cartRot[c] = v.rot;
    }
}

// How deep a bay must be for a vehicle of that kind (a baggage train with its carts is 15 m long).
float bayNeed(int kind) { return kind == V_BAGS ? 16.0f : kind == V_BUS ? 13.0f : kind == V_FUEL ? 10.0f : kind == V_STAIRS ? 8.5f : 6.5f; }

// The loading bay of a depot, and how far along its edge a truck can drive in and out.
void depotSpot(const std::vector<Vec2>& outline, Vec2& pos, float& rot, float& reach) {
    depotBay(outline, pos, rot);
    float longest = 0;
    for (size_t i = 0; i < outline.size(); i++) longest = std::max(longest, dist(outline[i], outline[(i + 1) % outline.size()]));
    reach = clampf(longest * 0.5f - 2.0f, 3.0f, 12.0f);
}

// ---------------------------------------------------------------- where people walk

// How a stand is served. The bridge needs a gate; small aircraft bring their own stairs.
struct Mode { bool ga, small, jet, bus, ownStairs, hand; };
Mode modeOf(const Airport& ap, const Stand& s, const Flight& f) {
    Mode m;
    m.ga = f.airline < 0;
    m.small = m.ga || ownStairs(f.ac);
    m.hand = m.ga || f.ac->seats <= 19;   // so few bags that the crew carries them
    m.jet = s.boarding == Boarding::Jetway && jetGeom(ap, s, f.ac).ok;
    m.bus = !m.jet && !m.ga && s.boarding == Boarding::Bus;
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
    if (nearestWall(t, it.pos, on, o, fi)) { d.pos = on; d.out = o; }
    return d;
}

// The door of the terminal that the passengers of a stand use: its gate. A stand without a gate
// (old designs) uses the nearest wall, and its passengers are not followed indoors.
Door standDoorOf(const Airport& ap, const Stand& s, int intl = -1) {
    const PolyArea* t = nullptr;
    int fi = 0;
    const TermItem* g = ap.gateOfStand(s, &t, &fi, false, intl);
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

// ... and of one flight: without a bridge it goes by the ground gate the flight was given. A private
// aircraft on a stand of the airlines has no door of its own: a car waits for its passengers.
Door doorOf(const Airport& ap, const Stand& s, const Flight& f, bool intl) {
    if (f.airline < 0 && s.use == 0) return Door();
    if (s.boarding != Boarding::Jetway && f.gateItem >= 0) {
        const PolyArea* t = nullptr;
        int fi = 0;
        const TermItem* g = ap.findGate(f.gateItem, &t, &fi);
        if (g && t) return wallDoor(*t, *g, fi);
    }
    return standDoorOf(ap, s, intl ? 1 : 0);
}

struct WP { Vec2 p; float h; int tag; };   // tag: -1 outdoors, -2 out of sight

AcDoor doorNo(const AircraftInfo* ac, int k) {
    const std::vector<AcDoor>& d = aircraftDoors(ac);
    return d[(size_t)std::max(0, std::min(k, (int)d.size() - 1))];
}
// Where the bus stands beside the stairs of door k, ahead of them: beside the rear ones, so that the
// buses of two doors next to each other have room.
float busAhead(int k) { return k == 0 ? kBusAhead : k == 1 ? -2.0f : k == 2 ? 4.5f : 3.5f; }

// From the aircraft door to the terminal door (or into the bus), in that order. dk = which door.
void walkApron(const Airport& ap, const Stand& s, const AircraftInfo* ac, const Door& d, const Mode& m, std::vector<WP>& w, int dk = 0) {
    const AcDoor D = doorNo(ac, dk);
    const float fwd = D.fwd, side = D.side, sill = D.sill;
    Vec2 n = s.nose(), sd = s.side();
    Vec2 door = s.parkPos(ac->L) + n * fwd + sd * side;
    if (m.jet) {
        JetGeom g = jetGeom(ap, s, ac, dk > 0);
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
        Vec2 busC = door + sd * (run + 7.0f) + n * busAhead(dk);
        w.push_back({busC - sd * 1.7f, 0, -1});
        w.push_back({busC, 0.4f, -2});
        return;
    }
    float lat = dot(foot - s.pos, sd) + 1.5f + (dk ? 2.5f : 0.0f);
    if (dk && !D.ahead) {   // behind the wing: out past its tip, then forward
        lat = std::max(lat, std::min(s.width * 0.5f - 0.8f, ac->span * 0.5f + 2.0f));
        w.push_back({foot + sd * (lat - dot(foot - s.pos, sd)), 0, -1});
    }
    Vec2 lane = s.pos + n * (s.length * 0.5f + 1.0f) + sd * lat;
    w.push_back({lane, 0, -1});
    if (d.ok) w.push_back({d.pos + d.out * 1.0f, 0, -1});
    else w.push_back({lane + n * (m.ga ? 4.0f : 40.0f), 0, -1});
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

JetGeom jetGeom(const Airport& ap, const Stand& s, const AircraftInfo* ac, bool second) {
    JetGeom g;
    const PolyArea* t = nullptr;
    int fi = 0;
    const TermItem* gate = ap.findGate(s.gateId, &t, &fi);
    if (!gate || !t) return g;
    g.hGate = floorBaseOf(*t, fi) + 0.3f;
    g.gate = gate->pos;
    g.out = normalize(s.pos - gate->pos);
    nearestWall(*t, gate->pos, g.gate, g.out, fi);
    float sill = 3.4f, sg = jetSide(s, gate->pos);   // the bridge docks on the side its gate is on
    g.door = s.pos + s.nose() * (s.length * 0.24f) + s.side() * (sg * (s.width * 0.05f + 1.9f));
    if (ac) {
        float fwd, side;
        aircraftDoor(ac, fwd, side, sill);
        if (second) { const AcDoor d = doorNo(ac, 2); fwd = d.fwd; side = d.side; sill = d.sill; }
        g.door = s.parkPos(ac->L) + s.nose() * fwd + s.side() * (side * sg);
    } else if (second) g.door = g.door - s.nose() * 14.0f;
    g.hDoor = sill;
    if (second) {   // it starts at a rotunda of its own, right behind the first one
        g.cab = g.door + s.side() * (sg * 1.3f);
        g.rotunda = jetGeom(ap, s, ac, false).rotunda - s.nose() * 5.0f;
    } else jetwayLayout(g.gate, g.out, g.door, s.side() * sg, g.rotunda, g.cab);
    g.ok = true;
    return g;
}

double offerSlotMinute(const Offer& o, int offerIdx, int k) {
    double m = o.firstMin + (o.perDay > 1 ? (double)(o.lastMin - o.firstMin) * k / (o.perDay - 1) : 0.0);
    return m + (double)((offerIdx * 7 + k * 3) % 5) + o.shift;
}

// ---------------------------------------------------------------- general aviation

// The private aircraft that visit: turboprops and small business jets most, the bigger business
// jets (built on regional jets) less, and now and then an airliner fitted out as a private jet -
// each only where its GA stand is big enough. weight = how often, against the others that fit.
namespace {
struct GaType { const char* id; const char* name; float weight; };
const GaType kGaFleet[] = {
    {"BE20", "KING AIR", 30}, {"C25B", "CITATION", 30}, {"B190", "BEECH 1900", 10}, {"DHC6", "TWIN OTTER", 8},
    {"LET410", "L-410", 5}, {"EMB110", "BANDEIRANTE", 5}, {"E135", "LEGACY (ERJ 135)", 9}, {"CRJ2", "CHALLENGER 850 (CRJ)", 6},
    {"A319", "ACJ319 (A319)", 3}, {"B737", "BBJ (737-700)", 3},
};
}  // namespace

bool Sim::gaSetup(Flight& f, const Stand& s) {
    float sum = 0;
    const int n = (int)(sizeof kGaFleet / sizeof kGaFleet[0]);
    std::vector<const AircraftInfo*> fit(n, nullptr);
    for (int k = 0; k < n; k++) {
        const AircraftInfo* ac = aircraftById(kGaFleet[k].id);
        if (ac && standFits(s, ac, nullptr)) { fit[k] = ac; sum += kGaFleet[k].weight; }
    }
    f.ac = nullptr;
    if (sum <= 0) return false;
    float r = frand() * sum;
    for (int k = 0; k < n && !f.ac; k++) {
        if (!fit[k]) continue;
        r -= kGaFleet[k].weight;
        if (r <= 0) f.ac = fit[k];
    }
    if (!f.ac) for (int k = n - 1; k >= 0 && !f.ac; k--) f.ac = fit[k];
    f.airline = -1;
    f.offer = -1;
    static const char* const who[] = {"AN AIR TAXI", "A BUSINESS TRIP", "A FAMILY", "A FLYING CLUB", "A MEDICAL FLIGHT", "A SALES TEAM", "AN ENGINEER", "A CHARTER"};
    f.owner = who[rnd() % 8];
    f.livery = (int)(rnd() % 48);
    char b[16];
    snprintf(b, sizeof b, "TC-%c%c%c", 'A' + (int)(rnd() % 26), 'A' + (int)(rnd() % 26), 'A' + (int)(rnd() % 26));
    f.call = b;
    return true;
}

// Private aircraft call in on their own, at the rate gaDemand() gives for the hour of the day,
// when a general-aviation stand is free. A short visit is an hour or so; a business trip keeps the
// aircraft half a day.
void Sim::spawnGA() {
    // how many come in an hour of the day, against the average hour: business travellers early and
    // late, little at night
    static const double k[24] = {0.1, 0.05, 0.05, 0.05, 0.1, 0.4, 1.2, 2.0, 2.2, 1.8, 1.4, 1.2,
                                 1.1, 1.2, 1.3, 1.5, 1.8, 2.0, 1.7, 1.2, 0.8, 0.5, 0.3, 0.15};
    int hour = (int)fmod(now / 3600.0 + 0.2, 24.0);   // arrivals come about ten minutes after the call
    const double rate = k[hour] / 24.0 * (120.0 / 3600.0);   // this check comes every two minutes
    auto call = [&](int si) {
        const Stand& s = ap->stands[si];
        Flight f;
        if (!gaSetup(f, s)) return;
        f.stand = f.stand0 = s.id;
        f.sta = now + 460 + frand() * 240;
        float u = frand();
        double stay = u < 0.45f ? 1800 + frand() * 3600 : u < 0.85f ? 3 * 3600 + frand() * 3 * 3600 : 8 * 3600 + frand() * 6 * 3600;
        // as long as there is room until the next one that is planned there, at least half an hour
        while (stay > 1800 && !freeFor(si, f.sta, f.sta + stay, -1)) stay *= 0.6;
        stay = std::max(1800.0, stay);
        if (!freeFor(si, f.sta, f.sta + stay, -1)) return;
        f.sdt = f.sta + stay;
        f.sta0 = f.sta;
        f.sdt0 = f.sdt;
        f.id = nextFlight++;
        flightNumbers(f);
        flights.push_back(f);
    };
    std::vector<int> own, shared;
    int gaCount = 0;
    for (size_t si = 0; si < ap->stands.size(); si++) {
        const Stand& s = ap->stands[si];
        if (standNode[si] < 0 || (s.use != 1 && (!gaShare || s.boarding == Boarding::Jetway))) continue;
        if (s.use == 1) gaCount++;
        bool taken = false;
        for (auto& g : flights)
            if (g.stand == s.id && g.ph < Phase::Pushback && g.ph != Phase::Cancelled && g.sta < now + 3600) taken = true;
        if (!taken) (s.use == 1 ? own : shared).push_back((int)si);
    }
    double want = gaDemand();
    if (gaCount) {
        double per = (want - (gaShare ? std::min(8.0, 0.6 * gaSharedStands()) : 0.0) * pow(std::max(0.3f, gaTariff), -1.3)) / gaCount;
        for (int si : own) if (frand() < per * rate) call(si);
    }
    if (!shared.empty() && frand() < std::min(8.0, 0.6 * gaSharedStands()) * pow(std::max(0.3f, gaTariff), -1.3) * rate) call(shared[rnd() % shared.size()]);
    gaRequestTick(k[hour]);
}

// ---------------------------------------------------------------- vehicles

void Sim::layBays(std::vector<Bay>& out) const {
    out.clear();
    for (size_t pi = 0; pi < ap->vparks.size(); pi++) {
        if (isDepot(ap->vparks[pi].kind)) continue;
        for (auto& b : parkLayout(*ap, ap->vparks[pi]).bays) {
            Bay y;
            (ParkBay&)y = b;
            y.park = (int)pi;
            out.push_back(y);
        }
    }
}

void Sim::buildVehicles() {
    vehicles.clear();
    drive.build(*ap);
    offroad = 0;
    offroadWhy.clear();
    bays_.clear();
    depots_.clear();
    for (size_t pi = 0; pi < ap->vparks.size(); pi++)
        if (isDepot(ap->vparks[pi].kind) && ap->vparks[pi].pts.size() >= 3) depots_.push_back((int)pi);
    layBays(bays_);
    // a new depot is filled half full on the first day, and that fuel is paid for like any other
    if (!fuelInit && !depots_.empty()) {
        fuelInit = true;
        fuelStock = fuelCapacity() * 0.5;
        fuelStockCost = fuelStock * fuelPrice();
        book(L_FUELSTOCK, fuelStockCost);
    }
    if (fuelStock > fuelCapacity()) {   // a depot pulled down: what it held goes with it
        fuelStockCost *= fuelCapacity() / fuelStock;
        fuelStock = fuelCapacity();
    }
    auto addV = [&](int kind, Vec2 home, float rot, int local, float front, float back) {
        SimVehicle v;
        v.kind = kind;
        v.home = v.pos = home;
        v.homeRot = v.rot = v.finalRot = rot;
        v.localStand = local;
        v.bayFront = front;
        v.bayBack = back;
        v.tank = kind == V_FUEL ? kTruckTank : 0.0f;
        for (int c = 0; c < 3; c++) {
            v.cart[c] = home - dirOf(rot) * (3.6f + 3.4f * c);
            v.cartRot[c] = rot;
        }
        vehicles.push_back(v);
    };
    if (!bays_.empty()) {
        // the fleet the airport owns, one of each kind in turn so that every park gets a mix
        if (!fleetInit) {
            fleetInit = true;
            for (int k = 0; k < V_KINDS; k++) fleet[k] = fleetNeed(k);
        }
        int left[V_KINDS];
        for (int k = 0; k < V_KINDS; k++) left[k] = fleet[k];
        static const int order[] = {V_BAGS, V_BUS, V_FUEL, V_STAIRS, V_TUG};   // the long ones first: they need the deep bays
        for (bool any = true; any;) {
            any = false;
            for (int kind : order) {
                if (left[kind] <= 0) continue;
                left[kind]--;
                if (addFleetVehicle(kind)) any = true;
                else left[kind] = 0;   // no bay takes this kind any more
            }
        }
        for (auto& v : vehicles) cartsBehind(v);
        return;
    }
    // An airport without a vehicle park keeps the equipment at each stand: in the front corners of
    // the stand itself, beside the nose of the aircraft - not on the stand next door.
    for (size_t si = 0; si < ap->stands.size(); si++) {
        const Stand& s = ap->stands[si];
        // what the aircraft that fit this stand take up, parked (and, for the back corners, on the way in)
        std::vector<GroundBox> acBox, acSwept, taken, acOnly;
        for (int i = 0; i < aircraftTypeCount(); i++) {
            const AircraftInfo* a = aircraftType(i);
            if (!aircraftFitsStand(a, s.width, s.length)) continue;
            if (a->base[0] || !aircraftInService(a, year)) continue;   // a version with winglets takes the same room
            aircraftBoxes(a, s.parkPos(a->L), s.rot, acBox, 0.8f);
            aircraftBoxes(a, s.parkPos(a->L), s.rot, acOnly, 0.8f);
            jobSpots(s, a, acBox, 1.0f);   // and the places the vehicles work at
            for (float u = -s.length * 0.5f; u < 0; u += 3.0f) aircraftBoxes(a, s.pos + s.nose() * u, s.rot, acSwept, 0.8f);
        }
        for (int kind : {V_BUS, V_BAGS, V_FUEL, V_STAIRS, V_TUG}) {   // the biggest first: they get the outer corners
            if (kind == V_FUEL && depots_.empty()) continue;   // nothing to fill it from
            if (kind == V_STAIRS && s.boarding != Boarding::StairCar && s.boarding != Boarding::Bus) continue;
            if (kind == V_BUS && s.boarding != Boarding::Bus) continue;
            // a baggage train is 14 m with its carts; it parks facing the tail, carts towards the front edge
            float vl = kind == V_BAGS ? 14.0f : vehLength(kind), vw = kind == V_BUS ? 2.6f : 2.4f;
            // the corners of the stand, front first (beside the nose, where no wing comes), facing its tail
            Vec2 home = s.pos - s.side() * (s.width * 0.5f + 5.0f);
            bool found = false;
            for (int pass = 0; pass < 2 && !found; pass++)   // pass 1: it may stand where a vehicle works (rather than on the next stand)
            for (int rear = 0; rear < 2 && !found; rear++)
                for (int col = 0; col < 3 && !found; col++)
                    for (float side : {1.0f, -1.0f}) {
                        float u = (s.length * 0.5f - vl * 0.5f - 1.0f) * (rear ? -1.0f : 1.0f);
                        float lat = side * (s.width * 0.5f - vw * 0.5f - 0.4f - 3.2f * col);
                        Vec2 c = s.pos + s.nose() * u + s.side() * lat;
                        GroundBox b = {c, s.nose(), vl * 0.5f, vw * 0.5f};
                        bool clear = fabsf(lat) + vw * 0.5f <= s.width * 0.5f;
                        for (auto& o : taken) if (clear && boxesOverlap(o, b)) clear = false;
                        for (auto& o : pass ? acOnly : acBox) if (clear && boxesOverlap(o, b)) clear = false;
                        if (rear) for (auto& o : acSwept) if (clear && boxesOverlap(o, b)) clear = false;
                        if (!clear) continue;
                        taken.push_back({c, s.nose(), vl * 0.5f + 0.5f, vw * 0.5f + 0.5f});
                        home = kind == V_BAGS ? c - s.nose() * (vl * 0.5f - 1.6f) : c;   // the tractor at the tail end of its box
                        found = true;
                        break;
                    }
            float half = vehLength(kind) * 0.5f;
            addV(kind, home, s.rot + kPi, (int)si, half + 2.0f, kind == V_BAGS ? 12.5f : half + 1.0f);
        }
    }
    for (auto& v : vehicles) cartsBehind(v);
}

int Sim::vehiclesFree(int kind) const {
    int n = 0;
    for (auto& v : vehicles) if (v.kind == kind && v.flight < 0 && v.pauseIdx < 0) n++;
    return n;
}

// A new vehicle of the fleet, into a free bay that is deep enough: in the park that has the fewest
// of its kind, so that every park gets a mix; there a bay of its own size rather than a longer one, and
// the nearest to a way out.
bool Sim::addFleetVehicle(int kind) {
    std::vector<char> used(bays_.size(), 0);
    std::vector<int> ofKind(ap->vparks.size(), 0);
    for (auto& v : vehicles) {
        if (v.bay >= 0 && v.bay < (int)used.size()) used[v.bay] = 1;
        if (v.kind == kind && v.park >= 0 && v.park < (int)ofKind.size()) ofKind[v.park]++;
    }
    int best = -1;
    float bs = 1e18f;
    for (size_t b = 0; b < bays_.size(); b++) {
        if (used[b] || bays_[b].depth + 0.01f < bayNeed(kind)) continue;
        float sc = ofKind[bays_[b].park] * 1e6f + (bays_[b].depth > 9.01f && bayNeed(kind) <= 9.0f ? 1e4f : 0.0f) + bays_[b].way;
        if (sc < bs) { bs = sc; best = (int)b; }
    }
    if (best < 0) return false;
    const Bay& bay = bays_[best];
    float half = bay.depth * 0.5f, len = kind == V_BAGS ? 3.2f : vehLength(kind);
    float fwd = half - 1.0f - len * 0.5f;   // its front a metre inside the front of the bay
    SimVehicle v;
    v.kind = kind;
    v.home = v.pos = bay.pos + dirOf(bay.rot) * fwd;
    v.homeRot = v.rot = v.finalRot = bay.rot;
    v.bayFront = half - fwd;
    v.bayBack = half + fwd;
    v.bay = best;
    v.park = bay.park;
    v.tank = kind == V_FUEL ? kTruckTank : 0.0f;
    cartsBehind(v);
    vehicles.push_back(v);
    return true;
}

// One vehicle less (sold): every index that points past it moves down.
void Sim::eraseVehicle(int vi) {
    if (vi < 0 || vi >= (int)vehicles.size()) return;
    vehicles.erase(vehicles.begin() + vi);
    auto fix = [&](int& x) { if (x == vi) x = -1; else if (x > vi) x--; };
    for (auto& f : flights) {
        f.eachVehicle(fix);
    }
    for (auto& v : vehicles) fix(v.blockedBy);
}

// The depot a fuel truck fills up at: the one nearest to its home.
bool Sim::depotBayOf(const SimVehicle& v, Vec2& pos, float& rot) const {
    float bd = 1e18f;
    for (int di : depots_) {
        Vec2 p;
        float r, reach;
        depotSpot(ap->vparks[di].pts, p, r, reach);
        float d = dist(p, v.home);
        if (d < bd) { bd = d; pos = p; rot = r; }
    }
    return bd < 1e17f;
}

// An idle fuel truck drives to the depot, fills up and comes home.
void Sim::sendToDepot(int vi) {
    SimVehicle& v = vehicles[vi];
    Vec2 bay;
    float brot;
    if (!depotBayOf(v, bay, brot)) return;
    float reach = 8;
    for (int di : depots_) { Vec2 p; float r, rc; depotSpot(ap->vparks[di].pts, p, r, rc); if (dist(p, bay) < 0.5f) reach = rc; }
    std::vector<Vec2> p = {v.pos};
    std::vector<unsigned char> anc = {1};
    v.revUntil = 0;
    if (v.state == 0) { p.push_back(v.pos + dirOf(v.rot) * v.bayOut()); anc.push_back(1); }
    else if (v.state == 2 && v.exitPath.size() > 1) {
        for (size_t k = 1; k < v.exitPath.size(); k++) { p.push_back(v.exitPath[k]); anc.push_back(1); }
        v.revUntil = dist(p[0], p[1]);
    }
    // into the lane at the end that is nearer, so that it stands along the lane at the loading bay;
    // from there the way home goes on through the far end if there is a way out, or back
    Vec2 ax = dirOf(brot), e0 = bay - ax * reach, e1 = bay + ax * reach;
    Vec2 in = dist(p.back(), e0) <= dist(p.back(), e1) ? e0 : e1;
    driveLeg(vi, p.back(), in, p, anc);
    p.push_back(in);
    anc.push_back(1);
    p.push_back(bay);
    anc.push_back(1);
    int stop = (int)p.size() - 1;
    homeLeg(vi, p, anc);
    v.exitPath.clear();
    v.state = 3;
    v.finalRot = v.homeRot;
    v.atPause = false;
    v.hasStop = false;
    setPath(v, p, anc);
    v.revFrom = p.size() >= 2 ? v.cum[p.size() - 2] : 1e9f;
    v.pauseIdx = stop;
    v.pause = 20;
    v.refuel = true;
}

// Where a vehicle stands to do its job at an aircraft, and how it drives in from the edge of the stand.
void Sim::jobPath(const Flight& f, int kind, std::vector<Vec2>& via, float& rot, int dk) const {
    const Stand& s = ap->stands[standIndex(f.stand)];
    const AircraftInfo* ac = f.ac;
    Vec2 n = s.nose(), sd = s.side();
    const AcDoor D = doorNo(ac, dk);
    const float fwd = D.fwd, side = D.side, sill = D.sill;
    Vec2 P = s.parkPos(ac->L);                 // the middle of the parked aircraft
    float off = dot(P - s.pos, n);             // ... ahead of the middle of the stand
    Vec2 door = P + n * fwd + sd * side;
    float hl = s.length * 0.5f, hw = s.width * 0.5f, run = std::max(3.0f, sill * 1.5f);
    via.clear();
    switch (kind) {
        case V_STAIRS:   // from the left, straight at the door
            via = {P + n * fwd + sd * (hw + 4.5f), door + sd * (run - 0.2f)};
            rot = atan2f(-sd.y, -sd.x);
            break;
        case V_BUS: {    // beside the foot of the stairs, facing the way the aircraft faces
            Vec2 svc = door + sd * (run + 7.0f) + n * busAhead(dk);
            via = {svc - n * 9.0f + sd * (hw + 4.5f - dot(svc - s.pos, sd)), svc - n * 9.0f, svc};
            rot = s.rot;
            break;
        }
        case V_FUEL: {   // behind the right wing, driven in from the back of the stand
            Vec2 svc = P - sd * (ac->W * 0.5f + 6.0f) - n * (ac->L * 0.30f);
            via = {s.pos - sd * (ac->W * 0.5f + 6.0f) - n * (hl + 4.5f), svc};
            rot = s.rot;
            break;
        }
        case V_BAGS: {   // along the right side of the nose to the forward hold
            float lat = ac->W * 0.5f + 3.5f, stn = off + ac->L * 0.22f;
            via = {s.pos - sd * (hw + 4.5f) + n * (hl - 1.0f), s.pos - sd * lat + n * std::min(hl - 1.0f, stn + 14.0f), s.pos - sd * lat + n * stn};
            rot = s.rot + kPi;
            break;
        }
        default: {       // the tug couples to the nose gear
            Vec2 svc = P + n * (ac->L * 0.5f + 3.4f);
            via = {svc - sd * (hw + 4.5f), svc};
            rot = s.rot + kPi;
            break;
        }
    }
    // Stands side by side leave no way in from the side: then along the edge of the stand from its
    // tail end (clear of the wings), and across to the job from there.
    int si = standIndex(f.stand);
    int c0 = drive.cellAt(via[0]);
    if (drive.w > 0 && si >= 0 && !(c0 >= 0 && drive.open(c0, si, si))) {
        float lat = dot(via[0] - s.pos, sd) >= 0 ? hw - 2.0f : -(hw - 2.0f);
        Vec2 tail = s.pos - n * (hl + 4.5f) + sd * lat;
        int ct = drive.cellAt(tail);
        if (ct >= 0 && drive.open(ct, si, si)) {
            Vec2 side0 = s.pos + n * dot(via[0] - s.pos, n) + sd * lat;   // the first point, moved in onto the edge of the stand
            std::vector<Vec2> nv = {tail, s.pos - n * (hl - 3.0f) + sd * lat, side0};
            for (size_t k = 1; k < via.size(); k++) nv.push_back(via[k]);
            via = nv;
        }
    }
}

// The way over aprons and service roads; when there is none, straight over the grass (and that is noted).
void Sim::driveLeg(int vi, Vec2 from, Vec2 to, std::vector<Vec2>& p, std::vector<unsigned char>& anc) const {
    auto push = [&](Vec2 q, unsigned char a) {
        if (!p.empty() && dist(p.back(), q) < 0.3f) { if (a) anc.back() = 1; return; }
        p.push_back(q);
        anc.push_back(a);
    };
    std::vector<GroundBox> avoid;   // vehicles that stand still: parked, or at work
    for (size_t i = 0; i < vehicles.size(); i++) {
        const SimVehicle& o = vehicles[i];
        if ((int)i == vi || (o.state != 0 && o.state != 2 && !o.atPause)) continue;
        vehicleBoxes(o, avoid, 1.0f);
    }
    int sa = -1, sb = -1;
    if (int c = drive.cellAt(from); c >= 0) sa = drive.stand[c];
    if (int c = drive.cellAt(to); c >= 0) sb = drive.stand[c];
    std::vector<Vec2> r;
    if (drive.route(from, to, sa, sb, avoid, r) || drive.route(from, to, sa, sb, {}, r)) {
        for (size_t k = 1; k + 1 < r.size(); k++) push(r[k], 0);
        return;
    }
    // no way on aprons and roads: the old straight way, around the stands
    std::vector<Vec2> s = {from};
    apronRoute(*ap, from, to, s);
    for (size_t k = 1; k + 1 < s.size(); k++) push(s[k], 0);
    if (drive.w > 0) {
        Sim* self = const_cast<Sim*>(this);
        self->offroad++;
        char b[200];
        snprintf(b, sizeof b, "A %s, %.0f,%.0f TO %.0f,%.0f", vehicleName(vehicles[vi].kind), from.x, from.y, to.x, to.y);
        self->offroadWhy = b;
    }
}

void setVehPath(SimVehicle& v, const std::vector<Vec2>& p, const std::vector<unsigned char>& anc) { setPath(v, p, anc); }

void Sim::sendVeh(int vi, const std::vector<Vec2>& via, float finalRot) {
    SimVehicle& v = vehicles[vi];
    std::vector<Vec2> p = {v.pos};
    std::vector<unsigned char> anc = {1};
    if (v.state == 0) {   // at home: out of the bay forwards first, into the aisle
        p.push_back(v.pos + dirOf(v.rot) * v.bayOut());
        anc.push_back(1);
    }
    driveLeg(vi, p.back(), via.front(), p, anc);
    for (auto& q : via) { p.push_back(q); anc.push_back(1); }
    v.exitPath.assign(via.rbegin(), via.rend());
    v.finalRot = finalRot;
    v.pauseIdx = -1;
    v.atPause = false;
    v.hasStop = false;
    v.revUntil = 0;
    v.state = 1;
    setPath(v, p, anc);
}

// Takes the nearest free vehicle of a kind and sends it to the aircraft. -1 = none free.
bool Sim::spare(int kind, const Flight& f) const {
    for (auto& o : flights) if (o.id != f.id && o.lackKind == kind && now - o.lackAt < 5) return false;
    return vehiclesFree(kind) > 0;
}

int Sim::busesOf(const Flight& f) const {
    int n = 0;
    for (auto& v : vehicles) if (v.kind == V_BUS && v.flight == f.id) n++;
    return n;
}

int Sim::doorsFor(const Flight& f, const Stand& s) const {
    if (!f.ac || f.airline < 0) return 1;
    int d = (int)aircraftDoors(f.ac).size();
    if (s.boarding == Boarding::Jetway) return s.bridges == 2 && d >= 3 ? 2 : 1;
    if (s.boarding == Boarding::Walk || ownStairs(f.ac)) return 1;
    return std::max(1, std::min(svcStairs[sizeGroup(f.ac->code)], d));
}

void Sim::tendDoors(Flight& f, bool jet, bool trucks, bool tick) {
    const Stand& s = ap->stands[standIndex(f.stand)];
    const int n = jet || trucks ? doorsFor(f, s) : 1;
    while ((int)f.more.size() < n - 1) {
        Flight::DoorWork d;
        d.door = jet ? 2 : (int)f.more.size() + 1;   // the second tunnel leads to the second door ahead of the wing
        f.more.push_back(d);
    }
    while ((int)f.more.size() > n - 1) {             // fewer are wanted now: those nobody uses drive away
        Flight::DoorWork& d = f.more.back();
        if (d.load > 0 || d.vBus >= 0 || d.board >= 0) break;
        if (d.vStairs >= 0) releaseVeh(d.vStairs);
        f.more.pop_back();
    }
    for (auto& d : f.more) {
        if (jet) { d.up = f.connected; continue; }
        if (d.vStairs < 0 && tick && f.vStairs >= 0 && spare(V_STAIRS, f)) d.vStairs = acquire(V_STAIRS, f, false, d.door);
        d.up = d.vStairs >= 0 && vehicles[d.vStairs].state == 2;
    }
}

// The stand got a bridge (or lost it) while its passengers were getting off or on.
void Sim::serveAnew(Flight& f, bool bus, bool agents) {
    auto shut = [&](int& s) { if (s >= 0) streams[s].open = false; s = -1; };
    // ---- getting off: who is on his way goes on, the others take the new one
    if (f.served && f.served != (bus ? 1 : 2) && !f.brdOpen && f.deb < f.paxIn) {
        if (!bus) {   // the buses are no use any more: those still aboard walk off
            f.streamDeb = -1;
            f.debLoad = 0;
            if (f.vBus >= 0) releaseVeh(f.vBus);
            if (f.vBusNext >= 0) releaseVeh(f.vBusNext);
            for (auto& d : f.more) { d.stream = -1; d.load = 0; if (d.vBus >= 0) releaseVeh(d.vBus); }
        } else if (f.streamDeb >= 0) {   // everybody has been sent off already: they go the way they know
            double last = std::max(f.tDebEnd, streamEnd(f.streamDeb));
            for (auto& d : f.more) if (d.stream >= 0) last = std::max(last, streamEnd(d.stream));
            f.debBase = f.paxIn;
            f.debLoad = 0;
            f.deb = (float)f.paxIn;
            f.crewOff = true;
            f.tDebEnd = last;
            f.streamDeb = -1;
            for (auto& d : f.more) { d.stream = -1; d.load = 0; }
        }
    }
    // ---- getting on
    if (f.brdOpen && !f.doorsClosed && f.airline >= 0 && f.busBoard != bus) {
        const int through = (agents ? f.paxGate : f.paxOut) - f.paxPre;
        if (!bus) {   // who stood at the door (or in the bus there) waiting to be driven walks out now
            int wait = std::max(0, through - f.gateBase);
            shut(f.streamGate);
            f.gateLoad = 0;
            if (f.vBus >= 0) releaseVeh(f.vBus);
            if (f.vBusNext >= 0) releaseVeh(f.vBusNext);
            f.streamBrd = addStream(f, true, wait, now + 10, 2.4f, -1, 0, agents);
            if (agents) f.streamGate = f.streamBrd;
        } else {      // who is through is on the way or aboard; the rest goes by bus
            shut(f.streamGate);
            f.streamBrd = -1;
            for (auto& d : f.more) shut(d.board);
            f.gateBase = f.brdDone = std::max(0, through);
            f.gateLoad = 0;
            f.gateLast = now;
        }
        f.busBoard = bus;
    }
    f.served = bus ? 1 : 2;
}

void Sim::toAircraft(Flight& f) {
    const bool jet = ap->stands[standIndex(f.stand)].boarding == Boarding::Jetway;
    const float gap = jet ? 2.2f : 2.9f;             // one at a time through a door
    auto last = [&](int si) { return streams[si].start.empty() ? -1e9 : streams[si].start.back(); };
    int to = f.streamGate;
    for (auto& d : f.more) if (d.board >= 0 && d.up && last(d.board) < last(to)) to = d.board;
    streams[to].start.push_back(std::max(now + 0.3, last(to) + gap));
}

int Sim::acquire(int kind, Flight& f, bool staged, int dk) {
    int si = standIndex(f.stand);
    if (si < 0) return -1;
    int out = 0;
    for (auto& v : vehicles) if (v.flight >= 0 || v.state != 0) out++;
    if (out >= hired[SR_DRIVER]) return -1;   // nobody left to drive it
    std::vector<Vec2> via;
    float rot = 0;
    jobPath(f, kind, via, rot, dk);
    int best = -1;
    float bd = 1e18f;
    for (size_t i = 0; i < vehicles.size(); i++) {
        const SimVehicle& v = vehicles[i];
        if (v.kind != kind || v.flight >= 0 || v.pauseIdx >= 0) continue;
        if (v.localStand >= 0 && v.localStand != si) continue;
        if (kind == V_FUEL && v.tank < 500) continue;   // empty: it has to fill up first
        float d = dist(v.pos, via[0]);
        if (kind == V_FUEL && v.tank + 1 < f.fuelKg - f.fuelGot) d += 400;   // rather one that carries all of it
        if (d < bd) { bd = d; best = (int)i; }
    }
    if (best < 0) return -1;
    if (staged) via.resize(1);   // it waits where the way into the stand begins
    vehicles[best].flight = f.id;
    vehicles[best].sill = doorNo(f.ac, dk).sill;
    sendVeh(best, via, rot);
    return best;
}

// The job is done: back out of the stand the way it came and drive home.
void Sim::releaseVeh(int& slot) {
    if (slot < 0) return;
    int vi = slot;   // the flight's hold on it goes; the index is still needed below
    SimVehicle& v = vehicles[vi];
    slot = -1;
    v.flight = -1;
    v.attached = false;
    v.aboard = 0;
    if (v.state == 0) return;
    if (v.kind == V_FUEL && v.tank < kTruckTank * 0.5f && fuelStock > 500 && !depots_.empty()) {
        bool busy = false;   // one truck at a time at the loading bay
        for (auto& o : vehicles) if (o.refuel) busy = true;
        if (!busy) { sendToDepot(vi); return; }
    }
    std::vector<Vec2> p = {v.pos};
    std::vector<unsigned char> anc = {1};
    v.revUntil = 0;
    if (v.state == 2 && v.exitPath.size() > 1) {
        for (size_t k = 1; k < v.exitPath.size(); k++) { p.push_back(v.exitPath[k]); anc.push_back(1); }
        v.revUntil = dist(p[0], p[1]);
    }
    homeLeg(vi, p, anc);
    v.exitPath.clear();
    v.state = 3;
    v.finalRot = v.homeRot;
    v.pauseIdx = -1;
    v.atPause = false;
    v.hasStop = false;
    setPath(v, p, anc);
    v.revFrom = p.size() >= 2 ? v.cum[p.size() - 2] : 1e9f;
}

// The way home: to just in front of its bay, then backing into it.
void Sim::homeLeg(int vi, std::vector<Vec2>& p, std::vector<unsigned char>& anc) const {
    const SimVehicle& v = vehicles[vi];
    // far enough out in the aisle that turning round there sweeps none of the neighbours; from
    // there it backs straight in
    float out = v.bay >= 0 ? v.bayOut() : v.bayFront + 5.0f + (v.kind == V_BAGS ? 6.0f : vehLength(v.kind) * 0.6f);
    Vec2 front = v.home + dirOf(v.homeRot) * out;
    driveLeg(vi, p.back(), front, p, anc);
    p.push_back(front);
    anc.push_back(1);
    p.push_back(v.home);
    anc.push_back(1);
}

// The apron bus calls at the terminal's bus gate: before it comes to the stand (departing
// passengers) or after it leaves it (arriving passengers), then it carries on.
void Sim::busRun(int vi, const Flight& f, bool toStand, int dk) {
    SimVehicle& v = vehicles[vi];
    const Stand& s = ap->stands[standIndex(f.stand)];
    Door d = doorOf(*ap, s, f, f.offer >= 0 && offers[f.offer].intl);   // its gate
    // its place at the bus gate: the first one along the wall that no other bus has taken
    Vec2 stop = d.pos + d.out * 6.0f;
    if (d.ok) {
        Vec2 along = perp(d.out);
        for (int k : {0, 1, -1, 2, -2, 3, -3}) {
            Vec2 c = d.pos + d.out * 6.0f + along * (16.0f * k);
            bool taken = false;
            for (size_t i = 0; i < vehicles.size(); i++)
                if ((int)i != vi && vehicles[i].kind == V_BUS && vehicles[i].hasStop && dist(vehicles[i].stopAt, c) < 10.0f) taken = true;
            int cc = drive.cellAt(c);
            if (taken || (drive.w > 0 && k != 0 && !(cc >= 0 && drive.open(cc, -1, -1)))) continue;
            stop = c;
            break;
        }
    }
    std::vector<Vec2> p = {v.pos};
    std::vector<unsigned char> anc = {1};
    v.pauseIdx = -1;
    v.atPause = false;
    v.revUntil = 0;
    v.hasStop = d.ok;
    v.stopAt = stop;
    if (toStand && v.state == 0) {   // at home: out of the bay forwards first
        p.push_back(v.pos + dirOf(v.rot) * v.bayOut());
        anc.push_back(1);
    }
    if (toStand) {
        std::vector<Vec2> via;
        float rot = 0;
        jobPath(f, V_BUS, via, rot, dk);
        if (d.ok) {
            driveLeg(vi, p.back(), stop, p, anc);
            p.push_back(stop);
            anc.push_back(1);
            v.pauseIdx = (int)p.size() - 1;
            v.pause = 70;
        }
        driveLeg(vi, p.back(), via[0], p, anc);
        for (auto& q : via) { p.push_back(q); anc.push_back(1); }
        v.exitPath.assign(via.rbegin(), via.rend());
        v.finalRot = rot;
        v.state = 1;
    } else {
        for (size_t k = 1; k < v.exitPath.size(); k++) { p.push_back(v.exitPath[k]); anc.push_back(1); }
        if (p.size() > 1) v.revUntil = dist(p[0], p[1]);
        if (d.ok) {
            driveLeg(vi, p.back(), stop, p, anc);
            p.push_back(stop);
            anc.push_back(1);
            v.pauseIdx = (int)p.size() - 1;
            v.pause = 45;
        }
        homeLeg(vi, p, anc);
        v.exitPath.clear();
        v.finalRot = v.homeRot;
        v.state = 3;
    }
    bool home = !toStand;
    setPath(v, p, anc);
    if (home && p.size() >= 2) v.revFrom = v.cum[p.size() - 2];
    if (v.pauseIdx <= 0) v.pauseIdx = -1;
}

// Another vehicle right in front of this one, in the way it is going.
int Sim::vehicleAhead(const SimVehicle& v, int self) const {
    if (v.ghost > 0) return -1;
    bool rev = v.s < v.revUntil - 0.05f || v.s > v.revFrom + 0.05f;
    Vec2 t = {cosf(v.rot), sinf(v.rot)};
    if (rev) t = t * -1.0f;
    float hl = vehLength(v.kind) * 0.5f, hw = v.kind == V_BUS ? 1.3f : 1.2f;
    static std::vector<GroundBox> ob, mine;
    mine.clear();
    vehicleBoxes(v, mine, 0);
    for (size_t i = 0; i < vehicles.size(); i++) {
        if ((int)i == self) continue;
        const SimVehicle& o = vehicles[i];
        if (dist(o.pos, v.pos) > 30) continue;
        // the crew of one stand without a vehicle park waits in its corners: they do not wait for each other
        if (v.localStand >= 0 && v.localStand == o.localStand) continue;
        ob.clear();
        vehicleBoxes(o, ob, 0);
        bool inside = false;   // already in each other's space: driving on is the way out
        for (auto& b : ob) for (auto& m : mine) if (!inside && boxesOverlap(b, m)) inside = true;
        if (inside) continue;
        for (auto& b : ob) {
            Vec2 d = b.c - v.pos;
            float along = dot(d, t), lat = fabsf(cross(t, d));
            float reach = std::fabs(dot(b.ax, t)) * b.hl + std::fabs(cross(b.ax, t)) * b.hw;   // how far the box reaches along t
            float side = std::fabs(cross(b.ax, t)) * b.hl + std::fabs(dot(b.ax, t)) * b.hw;    // ... and across
            if (along > 0 && along - reach < hl + 3.5f && lat < hw + side + 0.6f) return (int)i;
        }
    }
    return -1;
}

// The way to its next fixed point, again, around every other vehicle.
void Sim::replanLeg(int vi) {
    SimVehicle& v = vehicles[vi];
    size_t n = v.path.size();
    if (n < 2 || v.s < v.revUntil) return;
    size_t i = 1;
    while (i < n && v.cum[i] <= v.s) i++;   // the point it drives to
    size_t k = i;
    while (k < n && !(k < v.anchor.size() && v.anchor[k])) k++;
    if (k >= n) k = n - 1;
    std::vector<GroundBox> avoid;
    for (size_t j = 0; j < vehicles.size(); j++)
        if (j != (size_t)vi && dist(vehicles[j].pos, v.pos) < 120) vehicleBoxes(vehicles[j], avoid, 1.0f);
    int sa = -1, sb = -1;
    if (int c = drive.cellAt(v.pos); c >= 0) sa = drive.stand[c];
    if (int c = drive.cellAt(v.path[k]); c >= 0) sb = drive.stand[c];
    std::vector<Vec2> r;
    if (!drive.route(v.pos, v.path[k], sa, sb, avoid, r)) return;
    std::vector<Vec2> np(r.begin(), r.end() - 1);
    std::vector<unsigned char> na(np.size(), 0);
    na[0] = 1;
    int shift = (int)np.size() - (int)k;
    for (size_t j = k; j < n; j++) { np.push_back(v.path[j]); na.push_back(j < v.anchor.size() ? v.anchor[j] : 1); }
    int pause = v.pauseIdx >= (int)k ? v.pauseIdx + shift : -1;
    float waited = v.blocked;
    setPath(v, np, na);
    v.blocked = waited;   // a new way does not undo the wait: after long enough it goes through
    v.pauseIdx = pause;
    v.revUntil = 0;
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
    if (v.state == 0 || v.state == 2 || v.atPause) v.blockedBy = -1;
    if (v.state == 0 || v.state == 2) {
        float dr = angDiff(v.finalRot, v.rot);
        v.rot += clampf(dr, -1.4f * h, 1.4f * h);
        v.v = 0;
        return;
    }
    if (v.atPause) {
        if (v.refuel) {   // at the depot's loading bay: 200 kg a second out of the tanks
            float d = (float)std::min({200.0 * h, (double)(kTruckTank - v.tank), fuelStock});
            v.tank += d;
            fuelStock -= d;
            v.pause = v.tank < kTruckTank - 1 && fuelStock > 1 ? 5.0f : std::min(v.pause, 1.0f);
        }
        v.pause -= h;
        v.v = 0;
        if (v.pause <= 0) { v.atPause = false; v.pauseIdx = -1; v.hasStop = false; v.refuel = false; }   // its place is free again
        return;
    }
    if (v.path.size() < 2) { v.state = v.state == 1 ? 2 : 0; return; }
    float total = v.cum.back();
    float stopS = v.pauseIdx >= 0 && v.pauseIdx < (int)v.cum.size() ? v.cum[v.pauseIdx] : total;
    float remaining = stopS - v.s;
    bool rev = v.s < v.revUntil - 0.05f || v.s > v.revFrom + 0.05f;   // backing out of a stand / into its bay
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
    // vehicles keep their distance: wait for the one in front; after a few seconds take another way
    // round it; when that does not help either (two facing each other in a lane), one goes through
    if (v.ghost > 0) v.ghost -= h;
    int self = (int)(&v - vehicles.data());
    v.blockedBy = vehicleAhead(v, self);
    if (v.blockedBy >= 0) {
        const SimVehicle& o = vehicles[v.blockedBy];
        bool mutual = o.blockedBy == self;
        bool following = o.v > 0.5f && dot(dirOf(o.rot), dirOf(v.rot)) > 0.5f;   // behind one that drives on the same way
        if (mutual && self < v.blockedBy && v.blocked > 1.5f) {
            v.ghost = 5.0f;   // the other one takes another way round: this one goes on
            v.blocked = 0;
        } else {
            vmax = 0;
            if (!following) v.blocked += h;
            if (mutual && self > v.blockedBy && v.blocked > h && v.blocked < 2 * h + 1e-3f) replanLeg(self);   // give way at once
            if (v.blocked > 3.0f && fmodf(v.blocked, 4.0f) < h) replanLeg(self);
            if (v.blocked > 14.0f) { v.ghost = 6.0f; v.blocked = 0; }
        }
    } else v.blocked = std::max(0.0f, v.blocked - h);
    vmax = std::min(vmax, sqrtf(2 * 1.6f * std::max(0.0f, remaining)) + 0.2f);
    v.v += clampf(vmax - v.v, -3.5f * h, 1.4f * h);
    if (v.v < 0) v.v = 0;
    Vec2 before = v.pos;
    v.s = std::min(stopS, v.s + v.v * h);
    v.pos = polyAt(v.path, v.cum, v.s);
    trail(v.pos - before, rev);
    if (rev && v.kind == V_BAGS && v.s > v.revFrom) cartsBehind(v);   // backing into its bay: the carts straight behind it
    if (stopS - v.s < 0.15f) {
        v.v = 0;
        if (v.pauseIdx >= 0) { v.atPause = true; return; }
        float fr = angDiff(v.finalRot, v.rot);
        if (fabsf(fr) > 0.04f) v.rot += clampf(fr, -1.4f * h, 1.4f * h);
        else {
            v.rot = v.finalRot;
            v.state = v.state == 1 ? 2 : 0;
            if (v.state == 0) { v.pos = v.home; cartsBehind(v); }
        }
    }
}

// ---------------------------------------------------------------- passenger streams

int Sim::addStream(Flight& f, bool boarding, int count, double t0, float gap, int role, int part, bool open, int busVeh, int dk) {
    int si = standIndex(f.stand);
    if (si < 0 || (count <= 0 && !open)) return -1;
    const Stand& s = ap->stands[si];
    Mode m = modeOf(*ap, s, f);
    Door d = doorOf(*ap, s, f, f.offer >= 0 && offers[f.offer].intl);
    std::vector<WP> w;
    if (part == 2) {   // between the bus at the bus gate and the door
        Vec2 busStop = d.ok ? d.pos + d.out * 6.0f : s.pos;
        if (busVeh < 0) busVeh = f.vBus;
        if (busVeh >= 0 && busVeh < (int)vehicles.size() && vehicles[busVeh].hasStop) busStop = vehicles[busVeh].stopAt;
        w.push_back({busStop, 0.4f, -2});
        w.push_back({d.pos + d.out * 4.2f, 0, -1});
        w.push_back({d.pos + d.out * 0.6f, 0, -1});
    } else walkApron(*ap, s, f.ac, d, m, w, dk);
    if (boarding) std::reverse(w.begin(), w.end());
    if (w.size() < 2) w = {{s.pos, 0, -2}, {s.pos + s.nose(), 0, -2}};

    Stream st;
    st.flight = f.id;
    st.role = role;
    st.open = open;
    st.seed = hashU((unsigned)f.id * 977u + (boarding ? 31u : 7u) + (unsigned)part * 131u + (unsigned)dk * 613u + (unsigned)role * 17u + (unsigned)streams.size() * 7919u);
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
        Vec2 P = s.parkPos(L);
        if ((f.ph == Phase::TaxiIn && dist(f.pose.pos, s.pos) < 170) || (f.ph == Phase::Parked && now - f.tPark < 12))
            add(P + n * (L * 0.5f + 7.0f), s.rot + kPi, R_RAMP, false, 1, 1);      // the marshaller with the wands
        if (parked) {
            add(P + n * (L * 0.5f - 3.0f) + sd * (W * 0.5f + 5.0f), s.rot - 2.2f, R_RAMP, false, 0, 2);   // the ramp agent
            if (f.vBags >= 0 && vehicles[f.vBags].state == 2 && (f.bagOff < 1 || (f.bagOn > 0 && f.bagOn < 1))) {
                Vec2 hold = P - sd * (W * 0.5f + 0.9f) + n * (L * 0.22f - 1.5f);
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
    const int paxIn = f.paxIn, paxOut = f.paxOut;
    bool tick = (int)now != (int)(now - h);
    Mode m = modeOf(*ap, st, f);
    // a ramp team takes the aircraft over; without one nothing starts
    if (!f.ramp) {
        if (m.ga || 2 * (teamsBusy(false) + 1) <= hired[SR_RAMP]) { f.ramp = true; f.tSvc = now; }
        else {
            f.status = "ON STAND - NOBODY TO HANDLE IT";
            setWait(f, "NO FREE RAMP TEAM (STAFF: HIRE RAMP AGENTS)");
            if (tick) today().teamWait[0] += 1.0 / 60;
            return;
        }
    }
    double since = now - f.tSvc;
    std::string need;
    auto lack = [&](int kind) {   // no vehicle (or nobody to drive one): say so and count the waiting time
        if (tick) today().vehWait[kind] += 1.0 / 60;
        f.lackKind = kind;
        f.lackAt = now;
        return lackOf(kind);
    };
    // A long stay (a night stop, a private aircraft for the day): once everybody is off and the cabin
    // is clean it sleeps. The crews, the stairs and the trucks go and come back before it leaves.
    if (f.rest) {
        if (now < std::min(f.sdt - 45 * 60, f.tBoardPlan > 0 ? f.tBoardPlan - 1500 : 1e18)) {
            f.status = (f.offer >= 0 && offers[f.offer].night ? "NIGHT STOP - LEAVES " : "PARKED - LEAVES ") + hhmm(f.sdt);
            f.wait.clear();
            return;
        }
        f.rest = false;
        if (!m.ga) { f.ramp = false; return; }   // (a ramp team takes it over again)
        f.tSvc = now;
    }
    if (f.tBoardPlan == 0) {
        paxGate(f);
        f.tBoardPlan = f.sdt - (paxOut * paxBoardSecs(f) + 360);
        if (m.bus) {   // by bus it takes longer: forty at a time, the drive out to the stand, then up the stairs one by one
            const TermItem* g = ap->gateOfStand(st, nullptr, nullptr, false, f.offer >= 0 && offers[f.offer].intl ? 1 : 0);
            int loads = (paxOut + kBusSeats - 1) / kBusSeats;
            int doors = std::min(doorsFor(f, st), std::max(1, svcBuses[sizeGroup(ac->code)]));   // that many loads are set down at the same time
            f.tBoardPlan -= (paxOut * 3.3 + loads * (70 + (g ? dist(g->pos, st.pos) / 8.0 : 60.0))) / doors;
        }
        if (f.deb < paxIn) f.debTotal = paxIn;
    }
    // Passengers that are followed through the terminal come to the gate on their own feet and
    // are let through by the gate agents; the others (private aircraft, stands without a gate)
    // simply appear at the wall.
    const bool agents = f.gateItem >= 0 && !m.ga;
    const int booked = agents && f.paxInit ? f.paxDep - f.paxMissed : paxOut;
    if (!m.ga && (f.served != (m.bus ? 1 : 2) || (f.brdOpen && !f.doorsClosed && f.busBoard != m.bus))) serveAnew(f, m.bus, agents);
    float bagDur = 60 + std::max(paxIn, paxOut) * 1.1f;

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
        tendDoors(f, m.jet, !m.jet && !m.ownStairs, tick);
    }

    // buses that are under way with a load: to the terminal with arriving passengers, or out to the
    // aircraft with departing ones
    for (auto& t : f.busTrips) {
        if (t.veh < 0) continue;
        SimVehicle& b = vehicles[t.veh];
        if (!t.board) {
            if (b.atPause || b.state == 0) {   // at the terminal: its passengers walk in through the ground gate
                int s = addStream(f, false, t.n, now + 4, 0.9f, -1, 2, false, t.veh);
                if (s >= 0) f.termStreams.push_back(s);
                b.aboard = 0;
                b.flight = -1;
                t.veh = -1;
            }
        } else {
            if (!t.there && b.state == 2) { t.there = true; t.stream = addStream(f, true, t.n, now + 8, 3.3f, -1, 1, false, -1, t.door); }
            if (t.there) {
                int up = t.stream >= 0 ? streamCount(t.stream, true) : t.n;
                b.aboard = std::max(0, t.n - (t.stream >= 0 ? streamCount(t.stream, false) : t.n));
                if (up >= t.n) {   // everybody is up the stairs: the bus goes home
                    f.brdDone += t.n;
                    int v = t.veh;
                    t.veh = -1;
                    releaseVeh(v);
                }
            }
        }
    }
    f.busTrips.erase(std::remove_if(f.busTrips.begin(), f.busTrips.end(), [](const Flight::BusTrip& t) { return t.veh < 0; }), f.busTrips.end());

    // 2. passengers off. At the terminal door they become passengers of the terminal (sim_pax.cpp).
    if (!m.bus) {
        if (f.deb < paxIn) {
            const float gap = m.jet ? 2.2f : 2.9f;
            if (f.streamDeb < 0 && f.connected && since > 20) {
                // shared out between the doors that have their stairs, or have them coming
                int doors = 1;
                const int still = paxIn - f.debBase;   // (some may have gone by bus before the stand got its bridge)
                for (auto& d : f.more) { d.load = m.jet || d.vStairs >= 0 ? still : 0; if (d.load) doors++; }
                f.debLoad = still;
                for (auto& d : f.more) if (d.load) { d.load = still / doors; f.debLoad -= d.load; }
                f.streamDeb = addStream(f, false, f.debLoad, now + 12, gap, -1, 0);
                if (f.streamDeb >= 0) f.termStreams.push_back(f.streamDeb);
                f.tDebEnd = now + 12 + gap * f.debLoad;
            }
            int off = f.debBase + (f.streamDeb >= 0 ? std::min(f.debLoad > 0 ? f.debLoad : paxIn, streamCount(f.streamDeb, false)) : 0);
            bool all = f.streamDeb >= 0;
            double last = f.tDebEnd;
            for (auto& d : f.more) {
                if (d.load <= 0 || f.streamDeb < 0) continue;
                if (d.stream < 0 && (d.up || (!m.jet && d.vStairs < 0))) {   // (its stairs were taken away: through the front door after the others)
                    double t0 = d.up ? now + 14 : std::max(now + 5, last);
                    d.stream = addStream(f, false, d.load, t0, gap, -1, 0, false, -1, d.up ? d.door : 0);
                    if (d.stream >= 0) f.termStreams.push_back(d.stream);
                    d.tEnd = t0 + gap * d.load;
                }
                if (d.stream < 0) { all = false; continue; }
                off += std::min(d.load, streamCount(d.stream, false));
                last = std::max(last, d.tEnd);
            }
            if (all && !f.crewOff) {   // the crew goes last
                if (!m.ga) addStream(f, false, 6, last + 50, 4.0f, R_CREW, 0);
                f.crewOff = true;
                f.tDebEnd = last + (m.ga ? 25 : 95);
            }
            f.deb = (float)std::min(paxIn, off);
        }
    } else if (f.debBase < paxIn) {
        // by apron bus, forty at a time: one bus at the foot of each stairs, the next one waiting beside
        // the stand for its turn
        const int most = std::max(1, svcBuses[sizeGroup(ac->code)]);
        auto given = [&]() { int n = f.debBase + f.debLoad; for (auto& d : f.more) n += d.load; return n; };   // off, or getting off now
        auto tend = [&](int& vBus, int& stream, int& load, bool up, int door) {
            // (no bus before its stairs: two aircraft would wait for what the other one holds)
            if (vBus < 0 && tick && paxIn > given() && (door == 0 ? f.connected || f.vStairs >= 0 || m.ownStairs : up)) {
                if (f.vBusNext >= 0) {
                    vBus = f.vBusNext;
                    f.vBusNext = -1;
                    std::vector<Vec2> via;
                    float rot = 0;
                    jobPath(f, V_BUS, via, rot, door);
                    sendVeh(vBus, via, rot);
                } else if (door == 0 ? busesOf(f) < most : busesOf(f) < most && spare(V_BUS, f)) vBus = acquire(V_BUS, f, false, door);
            }
            bool ready = vBus >= 0 && vehicles[vBus].state == 2;
            if (door == 0 && need.empty() && paxIn > given()) {
                if (vBus < 0) { if (busesOf(f) == 0) need = lack(V_BUS); }
                else if (!ready) need = "APRON BUS ON ITS WAY";
            }
            if (stream < 0 && up && ready && since > 20 && paxIn > given()) {
                load = std::min(kBusSeats, paxIn - given());
                stream = addStream(f, false, load, now + (f.debBase ? 5 : 12), 2.9f, -1, 1, false, -1, door);
            }
            if (stream >= 0 && vBus >= 0) {
                int in = streamCount(stream, true);
                vehicles[vBus].aboard = in;
                if (in >= load) {   // this load is aboard: off to the terminal
                    Flight::BusTrip t;
                    t.veh = vBus;
                    t.n = load;
                    t.door = door;
                    busRun(vBus, f, false);
                    f.busTrips.push_back(t);
                    f.debBase += load;
                    load = 0;
                    stream = -1;
                    vBus = -1;
                }
            } else if (vBus >= 0 && paxIn <= given()) releaseVeh(vBus);   // nobody is left for it
        };
        tend(f.vBus, f.streamDeb, f.debLoad, f.connected, 0);
        for (auto& d : f.more) tend(d.vBus, d.stream, d.load, d.up, d.door);
        int idle = f.vBus >= 0 && f.streamDeb < 0 ? kBusSeats : 0, off = f.debBase + (f.streamDeb >= 0 ? std::min(f.debLoad, streamCount(f.streamDeb, false)) : 0);
        for (auto& d : f.more) { if (d.vBus >= 0 && d.stream < 0) idle += kBusSeats; if (d.stream >= 0) off += std::min(d.load, streamCount(d.stream, false)); }
        if (f.vBus >= 0 && f.vBusNext < 0 && tick && f.connected && paxIn - given() > idle && busesOf(f) < most) f.vBusNext = acquire(V_BUS, f, true);
        f.deb = (float)std::min(paxIn, off);
        if (f.debBase >= paxIn) {
            f.deb = (float)paxIn;
            f.crewOff = true;
            f.tDebEnd = now + 40;
            if (f.vBusNext >= 0) releaseVeh(f.vBusNext);   // not needed after all
        }
    }
    bool debDone = f.deb >= paxIn && now >= f.tDebEnd && (!m.bus || f.debBase >= paxIn || paxIn == 0);

    // 3. baggage off, to the reclaim belt
    if (f.bagOff < 1) {
        if (m.hand) f.bagOff = 1;
        else {
            if (f.vBags < 0 && tick) f.vBags = acquire(V_BAGS, f);
            if (f.vBags >= 0 && vehicles[f.vBags].state == 2) {
                f.bagOff = std::min(1.0f, f.bagOff + h / bagDur);
                if (f.bagOff >= 1) {   // with the bags to the baggage hall; they come out on the belt when it has got there
                    f.tBags = now + bagRun(f.vBags, f, false) + 40;
                    if (vehicles[f.vBags].flight >= 0) releaseVeh(f.vBags);
                    f.vBags = -1;
                }
            } else if (need.empty() && f.vBags < 0) need = lack(V_BAGS);
        }
    }
    if (f.bagOff >= 1 && !f.bagsOut) {
        f.bagsOut = true;
        if (m.hand || f.tBags < now) f.tBags = now + (m.hand ? 60 : 150);
    }

    // 4. fuel: a truck pumps what the route needs. An empty truck drives to the depot, the next one comes.
    if (f.fuelKg <= 0) f.fuel = 1;
    else if (f.fuel < 1 && since > 45) {
        if (f.vFuel < 0 && tick) {
            f.vFuel = acquire(V_FUEL, f);
            if (f.vFuel >= 0) f.fuelTrucks++;
        }
        if (f.vFuel >= 0 && vehicles[f.vFuel].state == 2) {
            SimVehicle& t = vehicles[f.vFuel];
            float rate = ac->kind == 'w' ? 60.0f : 30.0f;   // kilograms a second: a wide-body is filled through two hoses
            float d = std::min({rate * h, f.fuelKg - f.fuelGot, t.tank});
            t.tank -= d;
            f.fuelGot += d;
            sellFuel(d, f.airline < 0);
            f.fuel = std::min(0.999f, f.fuelGot / f.fuelKg);
            if (f.fuelGot >= f.fuelKg - 0.5f) { f.fuel = 1; releaseVeh(f.vFuel); }
            else if (t.tank <= 0.5f) releaseVeh(f.vFuel);
        } else if (f.vFuel < 0) {
            if (need.empty() && now > f.tBoardPlan) need = lack(V_FUEL);
            // no fuel to be had anywhere: a short flight leaves with what is in its tanks
            bool dry = fuelStock < 500;
            for (auto& v : vehicles) if (v.kind == V_FUEL && v.tank >= 500) dry = false;
            bool shortHop = f.offer < 0 || offers[f.offer].distKm <= 1500;
            if (dry && shortHop && now > f.sdt + 600) {
                f.fuelKg = f.fuelGot;
                f.fuel = 1;
                f.note = "LEFT WITHOUT REFUELLING: NO FUEL IN THE DEPOT";
            }
        }
    }

    // 5. cabin cleaning once everybody is off
    if (debDone && f.clean < 1) {
        if (!f.cleanTeam && (m.ga || 2 * (teamsBusy(true) + 1) <= hired[SR_CLEANER])) f.cleanTeam = true;
        if (f.cleanTeam) {
            f.clean = std::min(1.0f, f.clean + h / (120 + std::max(paxIn, paxOut) * 0.5f));
            if (f.clean >= 1) f.cleanTeam = false;
        } else {
            if (need.empty()) need = "NO FREE CLEANING TEAM (STAFF: HIRE CLEANERS)";
            if (tick) today().teamWait[1] += 1.0 / 60;
        }
    }

    // 6. the new crew goes aboard
    if (!f.crewOn && !f.brdOpen && now >= std::max(f.tBoardPlan - 420, f.tDebEnd + 30)) {
        if (!m.ga && !m.bus) addStream(f, true, 6, now, 4.0f, R_CREW, 0);
        f.crewOn = true;
    }

    // nothing is left to do, and it leaves much later: it sleeps
    // (the tanks are filled first, unless no truck has come for an hour)
    if (debDone && f.clean >= 1 && f.bagOff >= 1 && (f.fuel >= 1 || (f.vFuel < 0 && since > 3600)) && !f.brdOpen && !f.crewOn && f.busTrips.empty() &&
        f.sdt - f.sta >= 4 * 3600 && now < std::min(f.sdt - 75 * 60, f.tBoardPlan - 2700)) {
        f.rest = true;
        if (f.vStairs >= 0) releaseVeh(f.vStairs);
        if (f.vBus >= 0) releaseVeh(f.vBus);
        if (f.vBusNext >= 0) releaseVeh(f.vBusNext);
        for (auto& d : f.more) { if (d.vStairs >= 0) releaseVeh(d.vStairs); if (d.vBus >= 0) releaseVeh(d.vBus); }
        f.more.clear();
        if (!m.jet) f.connected = false;
        return;
    }

    // 7. boarding: the gate opens, the gate agents let the passengers through one by one
    if (!f.brdOpen && now >= f.tBoardPlan && debDone && f.clean >= 1 && f.connected) {
        f.brdOpen = true;
        f.tBoard = now;
        if (!m.bus) {
            if (agents) f.streamGate = addStream(f, true, 0, now, 1, -1, 0, true);
            int doors = 1, rest = paxOut;
            if (!agents) for (auto& d : f.more) if (d.up) doors++;
            if (!agents) for (auto& d : f.more) if (d.up && paxOut >= doors) { d.board = addStream(f, true, paxOut / doors, now + 5, 3.3f, -1, 0, false, -1, d.door); rest -= paxOut / doors; }
            f.streamBrd = agents ? f.streamGate : addStream(f, true, rest, now + 5, 3.3f, -1, 0);
        } else {
            f.busBoard = true;
            f.gateLast = now;
        }
    }
    if (f.brdOpen && !m.bus && agents && !f.doorsClosed)   // the further doors take passengers too, as soon as they can
        for (auto& d : f.more) if (d.up && d.board < 0) d.board = addStream(f, true, 0, now, 1, -1, 0, true, -1, d.door);
    if (f.brdOpen && m.bus && !f.doorsClosed) {
        // by bus: the gate agents let the passengers through all the time; who is through waits at
        // the door. A bus at the ground gate takes forty of them, drives out to the stand and sets
        // them down at the stairs; meanwhile the next one loads. At each stairs one bus sets down at a time.
        int through = (agents ? f.paxGate : booked) - f.paxPre;   // passengers that are ready to ride
        int atDoor = through - f.gateBase - f.gateLoad;            // ... and have no bus yet
        int toSend = booked - f.paxPre - f.gateBase;               // passengers that still have to leave the gate
        bool lastKnown = !agents || (f.paxInit && f.paxGate >= booked);
        auto atThe = [&](int door) { int k = 0; for (auto& t : f.busTrips) if (t.board && t.door == door) k++; return k; };
        bool prevDone = atThe(f.busDoor) == 0;   // the bus before has set its passengers down at that door
        const int driving = busesOf(f);
        if (f.vBus < 0 && tick && (toSend > 0 || (agents && !f.paxInit)) && driving < std::max(1, svcBuses[sizeGroup(ac->code)])) {
            f.vBus = acquire(V_BUS, f);
            if (f.vBus >= 0) {
                f.busDoor = 0;
                for (auto& d : f.more) if (d.up && atThe(d.door) < atThe(f.busDoor)) f.busDoor = d.door;
                prevDone = atThe(f.busDoor) == 0;
                busRun(f.vBus, f, true, f.busDoor);
                f.gateLoad = 0;
            }
        }
        if (f.vBus < 0) { if (need.empty() && toSend > 0 && driving == 0) need = lack(V_BUS); }
        else {
            SimVehicle& bus = vehicles[f.vBus];
            if (bus.atPause) {
                bool go = false;
                if (agents) {
                    if (f.streamGate < 0) f.streamGate = addStream(f, true, 0, now, 1, -1, 2, true, f.vBus);   // from the door to where this bus stands
                    // one after the other they walk out to it
                    while (f.streamGate >= 0 && atDoor > 0 && f.gateLoad < kBusSeats && now >= f.gateLast + 0.7) {
                        f.gateLast = std::max(f.gateLast + 0.7, now - 2.0);
                        streams[f.streamGate].start.push_back(now + 0.3);
                        f.gateLoad++;
                        atDoor--;
                    }
                    int in = f.streamGate >= 0 ? streamCount(f.streamGate, true) : f.gateLoad;
                    bus.aboard = in;
                    // it leaves when it is full, when everybody has come, or when nobody else has come for a while
                    bool full = f.gateLoad >= kBusSeats, nobody = atDoor <= 0 && now > f.gateLast + 90;
                    go = (full || (lastKnown && atDoor <= 0) || (nobody && f.gateLoad > 0)) && in >= f.gateLoad && prevDone;
                } else {
                    f.gateLoad = std::min(kBusSeats, toSend);
                    bus.aboard = f.gateLoad;
                    go = prevDone;
                }
                bus.pause = go ? std::min(bus.pause, 6.0f) : std::max(bus.pause, 30.0f);
                if (go) {
                    if (f.streamGate >= 0) streams[f.streamGate].open = false;
                    f.streamGate = -1;
                    if (f.gateLoad > 0) {
                        Flight::BusTrip t;
                        t.veh = f.vBus;
                        t.n = f.gateLoad;
                        t.board = true;
                        t.door = f.busDoor;
                        f.busTrips.push_back(t);
                        f.gateBase += f.gateLoad;
                        f.vBus = -1;
                    } else releaseVeh(f.vBus);   // nobody came: the bus goes home
                    f.gateLoad = 0;
                }
            } else if (bus.state == 2) {   // no gate on its way (there is no terminal): it has come straight out with its load
                Flight::BusTrip t;
                t.veh = f.vBus;
                t.n = std::min(kBusSeats, std::max(0, toSend));
                t.board = true;
                t.door = f.busDoor;
                bus.aboard = t.n;
                f.gateBase += t.n;
                if (t.n > 0) f.busTrips.push_back(t);
                else releaseVeh(f.vBus);
                f.vBus = -1;
                f.gateLoad = 0;
            } else if (need.empty() && bus.state == 1 && f.busTrips.empty()) need = "APRON BUS ON ITS WAY TO THE BUS GATE";
        }
    }
    f.gateOpen = agents && f.brdOpen && !f.doorsClosed;
    bool busBusy = false;
    if (f.brdOpen) {
        int n = f.paxPre;
        if (!m.bus) {
            n += f.brdDone + (f.streamBrd >= 0 ? streamCount(f.streamBrd, true) : 0);   // (brdDone: those who came by bus before the stand was rebuilt)
            for (auto& d : f.more) if (d.board >= 0) n += streamCount(d.board, true);
        } else {
            n += f.brdDone;
            for (auto& t : f.busTrips) {
                if (!t.board) continue;
                busBusy = true;
                if (t.there && t.stream >= 0) n += streamCount(t.stream, true);
            }
            if (f.vBus >= 0) busBusy = true;
        }
        f.brd = (float)std::min(std::max(paxOut, booked), n);
        // the gate (or its terminal) was pulled down while they boarded: nobody sends the others any more, they come by themselves
        if (!agents && !m.bus && !m.ga && f.streamBrd >= 0 && streams[f.streamBrd].open) {
            Stream& st = streams[f.streamBrd];
            for (int have = f.paxPre + f.brdDone + (int)st.start.size(); have < paxOut; have++) st.start.push_back(std::max(now + 5, (st.start.empty() ? now : st.start.back()) + 3.3));
            st.open = false;
            if (f.streamGate == f.streamBrd) f.streamGate = -1;
        }
        // whatever went wrong: an aircraft does not stand there for ever. Three quarters of an hour after its
        // time with nobody new aboard it leaves with those it has.
        if (f.brd != f.brdSeen) { f.brdSeen = f.brd; f.brdAt = now; }
        if (!f.doorsClosed && f.brd < booked && now > std::max(f.sdt, f.tBoard) + 2700 && now > f.brdAt + 2700 && ((busesOf(f) == 0 && f.lackAt < now - 600) || now > f.brdAt + 7200)) {
            int left = booked - (int)f.brd;
            if (agents && f.paxInit) { f.paxMissed += left; missedPax += left; }
            else f.paxOut = (int)f.brd;
            f.note = TextFormat("NOBODY NEW CAME ABOARD FOR %d MINUTES: IT LEAVES WITHOUT %d PASSENGERS", (int)((now - f.brdAt) / 60), left);
        }
    }
    bool aboard = (!agents || f.paxInit) && f.brd >= booked && (!m.bus || !busBusy || booked == 0);

    // 8. baggage on
    if (f.bagOn < 1) {
        if (m.hand) { if (f.brdOpen) f.bagOn = 1; }
        else if (f.bagOff >= 1 && now >= f.tBoardPlan - 420) {
            // The bags that were checked in, as they come out of the sorting: the first train takes what is ready
            // when it comes, another one fetches the rest. (Passengers who are not followed through a terminal:
            // all of their bags are ready.)
            const bool known = agents && f.paxInit;
            const int all = known ? f.bagChk : (int)(paxOut * kBagShare);
            const int ready = known ? std::min(all, (int)(f.bagSort + 0.01f)) : all;
            const bool more = known && !f.ciDone && !f.ciCut && now < f.sdt;   // somebody may still check one in
            const bool due = ready > f.bagLoad && (!more || ready - f.bagLoad >= 40 || now > f.sdt - 900) && (ready >= all || ready - f.bagLoad >= 40 || f.bagTrips == 0 || now > f.sdt - 420);
            if (f.vBags < 0 && tick && due) {
                f.vBags = acquire(V_BAGS, f);
                if (f.vBags >= 0) { bagRun(f.vBags, f, true); f.bagTrips++; f.bagCarry = 0; f.bagMove = 0; }
            }
            if (f.vBags >= 0 && vehicles[f.vBags].state == 2) {
                if (!f.bagCarry) { f.bagCarry = std::max(1, std::min(kTrainBags, ready - f.bagLoad)); f.bagMove = 0; }
                f.bagMove = std::min((float)f.bagCarry, f.bagMove + h / (0.8f + 40.0f / std::max(40, all)));
                if (f.bagMove >= f.bagCarry) {
                    f.bagLoad = std::min(all, f.bagLoad + f.bagCarry);
                    f.bagCarry = 0;
                    f.bagMove = 0;
                    releaseVeh(f.vBags);
                }
            } else if (need.empty() && f.vBags < 0 && due) need = lack(V_BAGS);
            f.bagOn = all > 0 ? std::min(0.99f, (f.bagLoad + f.bagMove) / all) : 0.0f;
            if (!more && f.bagLoad >= all && f.vBags < 0) f.bagOn = 1;
            // Bags that are not out of the hall ten minutes after its time (or that no train comes for in half an hour) stay behind.
            else if (f.brdOpen && aboard && f.vBags < 0 && now > std::max(f.sdt, f.tBoard) + (ready > f.bagLoad ? 1800 : 600)) {
                f.bagMiss = all - f.bagLoad;
                f.bagOn = 1;
                if (f.bagMiss > 0) f.note = TextFormat("%d BAGS WERE LEFT BEHIND: %s", f.bagMiss, ready > f.bagLoad ? "NO BAGGAGE TRAIN CAME FOR THEM" : "THEY WERE NOT SORTED IN TIME");
            }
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
        if (f.vBusNext >= 0) releaseVeh(f.vBusNext);
        for (auto& d : f.more) {
            if (d.board >= 0) streams[d.board].open = false;
            if (d.vStairs >= 0) releaseVeh(d.vStairs);
            if (d.vBus >= 0) releaseVeh(d.vBus);
        }
        for (auto& t : f.busTrips) if (t.veh >= 0) { int v = t.veh; t.veh = -1; releaseVeh(v); }
        f.busTrips.clear();
        today().pax += paxIn + (int)f.brd;
        if (!m.ga) { today().mood.bagsOut += f.bagLoad; today().mood.bagsMissed += f.bagMiss; }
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
    else if (f.deb < paxIn) {
        snprintf(b, sizeof b, "DEBOARDING %d/%d", (int)f.deb, paxIn);
        f.status = f.streamDeb >= 0 || f.debBase > 0 ? b : "ON STAND - ENGINES OFF";
    } else if (!f.brdOpen) {
        if (!debDone) f.status = m.bus && f.debBase < paxIn ? "THE LAST BUS IS LOADING" : "CREW LEAVING THE AIRCRAFT";
        else if (f.clean < 1) f.status = "CABIN CLEANING";
        else f.status = "READY - BOARDING AT " + hhmm(f.tBoardPlan);
    } else if (!aboard) {
        snprintf(b, sizeof b, "BOARDING %d/%d", (int)f.brd, booked);
        f.status = b;
        if (agents && need.empty() && now > f.sdt - 240 && f.paxGate < booked) 
            need = f.cutDone ? std::string("THE LAST PASSENGERS AT THE GATE ARE GOING THROUGH")
                             : "PASSENGERS STILL ON THEIR WAY - WAITS UNTIL " + hhmm(paxWaitUntil(f));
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
        "  THE DEPARTURE (OPERATIONS > TIMES). FIRST CHOICE IS THE CLASS THE AIRLINE ASKED FOR (SEE 8), THEN A",
        "  BETTER CLASS, AND ONLY THEN A WORSE ONE - THAT COSTS A COMPENSATION.",
        "A CONTRACT IS REFUSED WHEN NO STAND FITS THE TYPE OR NO CONNECTED RUNWAY IS LONG ENOUGH.",
        "OPERATIONS START WITH EVERY STAND OCCUPIED. EVERY FLIGHT ARRIVES AND LEAVES WITH A FULL CABIN.",
        "AN AIRCRAFT THAT STAYS OVER MIDNIGHT IS IN THE WAY OF THE NEXT MORNING'S FLIGHTS ON ITS STAND.",
        "# 2  ARRIVAL - WHAT AN INBOUND AIRCRAFT WAITS FOR",
        "7 MIN BEFORE ITS SLOT IT ENTERS THE HOLD. IT IS CLEARED FOR THE APPROACH ONLY WHEN ALL ARE TRUE:",
        "  A  IT HAS A STAND TO GO TO (SEE 'STAND STILL OCCUPIED' BELOW)",
        "  B  WAKE TURBULENCE SPACING SINCE THE PREVIOUS APPROACH CLEARANCE ON THAT RUNWAY (AND ON A PARALLEL",
        "     ONE CLOSER THAN 760 M): 75 S, 120 S BEHIND A HEAVY, 150-180 S FOR A SMALLER ONE BEHIND A HEAVY",
        "     OR AN A380 (SEE 6). +90 S IF THAT ONE MUST BACKTRACK. A PARALLEL 760-1035 M AWAY: 30 S STAGGER.",
        "  C  EVERYBODY WHO USES THE RUNWAY (OR ONE THAT CROSSES IT) BEFORE IT - LANDING, LINING UP, TAKING",
        "     OFF - WILL HAVE LEFT IT 15 S BEFORE IT REACHES THE DECISION HEIGHT",
        "  D  AN AIRCRAFT HOLDING SHORT FOR TAKE-OFF, OR WAITING TO CROSS THE RUNWAY, GETS ITS GAP FIRST",
        "  E  A TAXI ROUTE FROM A RUNWAY EXIT TO THE STAND CAN BE RESERVED (SEE 3)",
        "WHICH RUNWAY: OF THOSE OPEN FOR ARRIVALS (SEE 6) THE ONE WITH THE SHORTEST WAY TO THE STAND - EVERY",
        "  RUNWAY TO CROSS ON THE WAY COUNTS AS 700 M MORE - THAT CAN TAKE IT NOW; ONE MORE THAN 2.5 KM",
        "  FARTHER IS NOT WORTH IT, THEN IT WAITS FOR THE NEAR ONE.",
        "STAND STILL OCCUPIED WHEN THE AIRCRAFT CALLS IN? THEN, IN THIS ORDER:",
        "  1  ANOTHER STAND THAT IS FREE AND NO WORSE FOR THE AIRLINE: IT GOES THERE.",
        "  2  THE STAND WILL BE FREE WITHIN THE 'GROUND WAIT' TIME (10 MIN, OPERATIONS > TIMES): IT LANDS AND HOLDS",
        "     SHORT ON A TAXI PATH NEAR THE APRON THAT NOBODY ELSE NEEDS, UNTIL THE STAND IS FREE. IF THAT",
        "     TAKES LONGER THAN THE GROUND WAIT TIME IT IS SENT TO ANY OTHER FREE STAND FROM THERE.",
        "  3  ANY OTHER FREE STAND, EVEN OF A WORSE CLASS (A REMOTE STAND INSTEAD OF A JETWAY): IT IS",
        "     SERVED THERE, THE AIRLINE GETS A COMPENSATION.",
        "  4  IT STAYS IN THE HOLD. AFTER THE GROUND WAIT TIME IN THE AIR IT MAY TAKE AN EMPTY STAND THAT",
        "     ANOTHER FLIGHT IS PLANNED ON LATER.",
        "AFTER 25 MIN IN THE HOLD (OPERATIONS > TIMES) IT DIVERTS TO ANOTHER AIRPORT (PENALTY 1500).",
        "FINAL: 9 KM OUT ON A 3 DEGREE GLIDE PATH, GEAR DOWN, FULL FLAPS, AT THE APPROACH SPEED OF THE TYPE.",
        "  IN A CROSSWIND THE NOSE POINTS INTO THE WIND (CRAB) AND IS KICKED STRAIGHT IN THE FLARE.",
        "AT 55 M HEIGHT THE RUNWAY MUST BE EMPTY (NOBODY ON IT, CROSSING IT, OR ON A RUNWAY THAT CROSSES IT).",
        "  IF NOT: GO-AROUND - FULL THRUST, GEAR UP,",
        "  STRAIGHT AHEAD OVER THE RUNWAY, ONE CIRCUIT (ABOUT 5 MIN) AND BACK TO THE HOLD FOR A NEW CLEARANCE.",
        "TOUCHDOWN (ICAO THREE SEGMENTS): 450 M PAST THE THRESHOLD (OVER 120 KT), ELSE 250 M. THEN 10 S OF",
        "  TRANSITION: SPOILERS UP, REVERSE THRUST, 10 KT LOST. THEN WHEEL BRAKES DOWN TO THE TURN-OFF SPEED",
        "  OF THE EXIT (ITS BENDS AND ITS TAXI SPEED). IT LEAVES AT THE FIRST EXIT THAT NORMAL BRAKING",
        "  (1.5-2.2 M/S2) REACHES, ELSE FIRM BRAKING (UP TO 3 M/S2), ELSE STOPS, TURNS ROUND AND TAXIES BACK.",
        "  FIRST RAPID EXIT, NORMAL BRAKING: ATR 72 1310 M, A320 1840, A330 2120, 777 2230 (FIRM: 1170, 1640, 1860, 1950).",
        "THE RUNWAY IS GIVEN FREE WHEN THE AIRCRAFT IS 30 M CLEAR OF ITS EDGE.",
        "# 3  TAXI - HOW IT FINDS ITS WAY AND WHO GIVES WAY",
        "ROUTE: THE SHORTEST WAY OVER THE TAXI PATHS (DIJKSTRA). ONE-WAY PATHS ARE OBEYED, RUNWAYS ARE",
        "  AVOIDED (THEY COUNT 1.6 TIMES THEIR LENGTH), OTHER STANDS ARE NEVER DRIVEN THROUGH.",
        "NO HEAD-ON TRAFFIC: A ROUTE IS GRANTED ONLY IF NO OTHER RESERVED ROUTE USES ONE OF ITS TAXI PATHS IN",
        "  THE OPPOSITE DIRECTION. PATHS ARE GIVEN BACK ONE BY ONE AS THE AIRCRAFT PASSES THEM.",
        "JUNCTIONS: FIRST COME, FIRST SERVED. THE OTHER AIRCRAFT STOPS 24 M BEFORE THE JUNCTION.",
        "QUEUES: AN AIRCRAFT STOPS 18 M BEHIND THE ONE IN FRONT. THIS FORMS THE LINE AT THE RUNWAY.",
        "RUNWAY CROSSINGS: WHERE A TAXI ROUTE GOES ACROSS ANOTHER RUNWAY (ITS STRIP: HALF ITS WIDTH + 40 M FROM",
        "  THE CENTRELINE) THE AIRCRAFT HOLDS SHORT UNTIL THE TOWER CLEARS IT: NOBODY LANDING OR TAKING OFF",
        "  THERE, AND NO LANDING AIRCRAFT DUE BEFORE IT IS ACROSS (+25 S). WHILE IT CROSSES NOBODY TAKES OFF",
        "  OR LANDS THERE. AFTER 45 S OF WAITING THE DEPARTURES THERE LET IT GO FIRST.",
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
        "  BY BUS IT OPENS EARLIER: THE GATE AGENTS LET PASSENGERS THROUGH TO THE DOOR, A BUS TAKES UP TO 40.",
        "  IT LEAVES WHEN FULL, WHEN EVERYBODY HAS COME, OR AFTER 90 S WITH NOBODY NEW; THE NEXT BUS TAKES THE",
        "  REST. AT THE STAND EVERYBODY CLIMBS THE STAIRS (3.3 S EACH).",
        "DOORS CLOSE WHEN EVERY PASSENGER WHO MADE IT TO THE GATE IS ABOARD, BAGS LOADED, FUELLING DONE - NOT",
        "  EARLIER THAN 4 MIN BEFORE DEPARTURE TIME. STAIRS LEAVE OR THE BRIDGE RETRACTS (30 S).",
        "VEHICLES COME FROM THE VEHICLE PARKS (EVERY KIND SHARES THEM), EACH WITH A DRIVER (HR). IF NO VEHICLE",
        "  OR NO DRIVER IS FREE THE FLIGHT WAITS AND SAYS SO. THE COO BUYS AND SELLS VEHICLES (OPERATIONS > VEHICLES).",
        "FUEL IS BOUGHT IN (FINANCE > FUEL) AND KEPT IN THE FUEL DEPOT; A FUEL TRUCK FILLS UP THERE (40 T) AND",
        "  PUMPS WHAT EACH FLIGHT NEEDS FOR ITS ROUTE. NO FUEL IN THE DEPOT = THE AIRCRAFT WAITS.",
        "# 5  DEPARTURE - WHAT AN OUTBOUND AIRCRAFT WAITS FOR",
        "PUSHBACK NEEDS: A TUG COUPLED TO THE NOSE GEAR, AND A TAXI ROUTE TO THE RUNWAY THAT CAN BE RESERVED",
        "  (NOBODY COMING THE OTHER WAY, NOBODY ROUTED OVER THE TAXI PATH THE TAIL IS PUSHED INTO).",
        "  AN AIRLINER THAT HAS BEEN READY FOR 6 MIN GETS ITS TURN: NO NEW ARRIVAL IS ROUTED AGAINST IT.",
        "  ONE PUSH AT A TIME WHERE TWO MEET: WHILE ANOTHER AIRCRAFT IS PUSHED BACK (OR STARTS ITS ENGINES)",
        "  ON OR BESIDE THE WAY THIS ONE WILL BE PUSHED, IT WAITS UNTIL THAT ONE HAS TAXIED AWAY.",
        "THE TUG PUSHES IT BACK TAIL FIRST TO THE FIRST JUNCTION AND TURNS THE TAIL INTO THE OTHER PATH, SO",
        "  THE NOSE POINTS THE WAY OUT. WITHOUT A JUNCTION THE TUG TURNS IT ROUND ON THE SPOT.",
        "ENGINE START TAKES 60 S, THE TUG DRIVES HOME, WING WALKERS LEAVE.",
        "RUNWAY ENTRY: THE NEAREST ONE THAT LEAVES ENOUGH RUNWAY FOR THE TYPE (INTERSECTION TAKE-OFF),",
        "  OTHERWISE IT BACKTRACKS ON THE RUNWAY TO THE END AND TURNS ROUND.",
        "WHICH RUNWAY: OF THOSE OPEN FOR DEPARTURES (SEE 6) THE CHEAPEST WAY OUT: THE TAXI ROUTE, 700 M FOR",
        "  EVERY RUNWAY TO CROSS, 400 M FOR EVERY AIRCRAFT ALREADY IN THE LINE FOR IT; A RUNWAY TOO SHORT FOR",
        "  THE FLIGHT ONLY IF THERE IS NO OTHER.",
        "IT HOLDS SHORT OF THE RUNWAY UNTIL: THE RUNWAY (AND ANY RUNWAY THAT CROSSES IT) IS EMPTY, NOBODY",
        "  CROSSES IT, NO LANDING AIRCRAFT WOULD ARRIVE WITHIN THE TIME IT NEEDS TO LINE UP AND TAKE OFF (PLUS",
        "  A MARGIN), AND THE WAKE TURBULENCE OF THE PREVIOUS TAKE-OFF HAS GONE: 60 S, 120 S BEHIND A HEAVY.",
        "NOBODY WAITS ON THE RUNWAY: LINE UP, 4 S, FULL THRUST, ROTATE AT 1.05 X APPROACH SPEED, GEAR UP.",
        "THE RUNWAY IS GIVEN FREE WHEN THE AIRCRAFT IS 45 M HIGH.",
        "# 6  RUNWAYS IN USE (THE TOWER, OPERATIONS > RUNWAYS)",
        "TAKE-OFFS AND LANDINGS ARE INTO THE WIND, PARALLEL RUNWAYS THE SAME WAY. A RUNWAY TURNS ROUND ONLY",
        "  WITH 5 KT OF TAILWIND AND WHEN NO AIRCRAFT IS ON FINAL, ON IT OR TAXIING OUT TO IT.",
        "WHAT EACH RUNWAY IS FOR: ARRIVALS, DEPARTURES, BOTH (MIXED), CLOSED - OR AUTO: THE GROUP OF PARALLEL",
        "  RUNWAYS THAT SUITS THE WIND BEST IS USED. ONE RUNWAY DOES BOTH; OF TWO OR MORE THE ONE NEAREST THE",
        "  STANDS TAKES THE DEPARTURES, THE OTHERS THE ARRIVALS, WHO CROSS IT BETWEEN TWO TAKE-OFFS.",
        "TWO RUNWAYS THAT CROSS: ONE LANDING OR TAKE-OFF AT A TIME ON BOTH. PARALLEL RUNWAYS: CLOSER THAN",
        "  760 M = WAKE SPACING AS IF ONE RUNWAY; 760-1035 M = APPROACHES STAGGERED 30 S; FARTHER = INDEPENDENT.",
        "WAKE CATEGORIES: LIGHT = CODE A-B AND PRIVATE AIRCRAFT, MEDIUM = CODE C, HEAVY = WIDE-BODIES AND",
        "  CODE D-E, SUPER = A380.",
        "# 7  PASSENGERS IN THE TERMINAL",
        "EVERY PASSENGER IS ONE PERSON WHO WALKS THE SHORTEST WAY ROUND WALLS AND FURNITURE. WALLS STOP PEOPLE,",
        "  ZONES DO NOT: WHERE THE WALL ROUND THE SECURED ZONE HAS A GAP THEY WALK STRAIGHT THROUGH, UNCHECKED.",
        "  EVERY UNSCREENED PASSENGER WHO BOARDS IS A SECURITY BREACH AND COSTS 10.",
        "THEY COME 80 TO 35 MIN BEFORE DEPARTURE. 1 IN 4 HAS CHECKED IN ONLINE AND GOES STRAIGHT TO SECURITY;",
        "  OF THE OTHERS 1 IN 5 USES A SELF CHECK-IN MACHINE IF THERE IS ONE, THE REST A DESK OF THEIR FLIGHT.",
        "CLICK A PASSENGER (CUTAWAY ON) TO SEE WHAT HE OR SHE IS DOING, WHAT IS DONE, AND THE TIME IN LINES.",
        "CHECK-IN: ONE DESK = ONE AGENT. A FLIGHT'S CHECK-IN IS OPEN FROM 90 TO 30 MIN BEFORE DEPARTURE",
        "  (OPERATIONS > TIMES).",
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
        "  PASSENGER AT A TIME. WHO HAS NOT CHECKED IN IS NOT WAITED FOR; WHO HAS, AND IS NOT AT THE GATE, FOR",
        "  10 MIN AT MOST. EVERYBODY LEFT BEHIND COSTS THE AIRPORT 40, OR 90 WHEN CHECKED IN.",
        "ARRIVALS: GATE - PASSPORT IF INTERNATIONAL - BAGGAGE BELT INSIDE THE SECURED ZONE (7 IN 10 HAVE A",
        "  BAG) - ONE-WAY EXIT - ENTRANCE DOOR. NOBODY COMES IN THROUGH A ONE-WAY EXIT.",
        "ROOMS: A SPACE CLOSED BY WALLS, WITH A DOOR, THAT IS GIVEN A USE. SHOPS, CAFES, RESTAURANTS, DUTY FREE",
        "  AND LOUNGES ARE FITTED OUT BY THEIR TENANTS, WHO PAY RENT PER M2 EVERY DAY (SHOP 6, CAFE 8,",
        "  RESTAURANT 7, DUTY FREE 14, LOUNGE 5). OFFICES, WCS AND STAFF ROOMS ARE OUR OWN.",
        "# 8  STANDS, GATES AND WHAT THE AIRLINES PAY",
        "THERE ARE TWO KINDS OF GATE:",
        "  JETWAY GATE  ON FLOOR 1 OR 2 OF THE TERMINAL. A BRIDGE LEADS FROM IT TO ONE STAND THAT LIES WITHIN",
        "               10 M OF THE BUILDING. ONE BRIDGE MAY SERVE TWO JETWAY GATES ON DIFFERENT FLOORS: THEN",
        "               PASSENGERS BOARD FROM THE UPPER FLOOR AND ARRIVE THROUGH THE LOWER ONE (OR ONE GATE",
        "               IS DOMESTIC, THE OTHER INTERNATIONAL). THE BRIDGE DOCKS ON THE SIDE ITS GATE IS ON.",
        "  GROUND GATE  ON THE GROUND FLOOR. PASSENGERS WALK OUT TO A STAND THAT LIES AT THE TERMINAL (WITHIN",
        "               10 M), OR AN APRON BUS TAKES THEM TO A STAND FARTHER OUT.",
        "GROUND GATES BELONG TO NO STAND, AND NOBODY ASSIGNS THEM. LIKE A CHECK-IN DESK, A FLIGHT GETS ONE WHEN",
        "  IT NEEDS IT: THE GATE WITH THE FEWEST FLIGHTS, SO NO GATE TAKES A SECOND FLIGHT BEFORE EVERY GATE HAS",
        "  ONE. AMONG EQUALS BY SIZE: UP TO 150 PASSENGERS A GATE WITH 2 AGENTS (1 DESK), UP TO 330 ONE WITH 4",
        "  (2 DESKS), MORE THAN THAT ONE WITH 6 (3 DESKS). INTERNATIONAL FLIGHTS GET GATES IN THE INTERNATIONAL",
        "  ZONE, DOMESTIC ONES THE OTHERS. REMOTE STANDS USE ANY GROUND GATE, STANDS AT THE TERMINAL THOSE",
        "  WITHIN 120 M. IS THE GATE STILL FULL OF ANOTHER FLIGHT SHORTLY BEFORE BOARDING, THE FLIGHT MOVES.",
        "STAIRS AND BUSES (OPERATIONS > VEHICLES): ON A STAND WITHOUT A BRIDGE A SINGLE-AISLE AIRCRAFT CAN HAVE",
        "  1 OR 2 STAIR TRUCKS, A WIDE-BODY UP TO 3, A GIANT UP TO 4 - ONE AT EACH DOOR - AND 1 TO 8 BUSES AT A",
        "  TIME. TWICE THE DOORS, HALF THE TIME. THE FURTHER STAIRS ONLY COME WHEN NOBODY WAITS FOR HIS FIRST.",
        "DOUBLE BRIDGE: A STAND OF CODE D, E OR F WITH A JETWAY CAN HAVE A SECOND TUNNEL TO THE SECOND DOOR",
        "  (DESIGN MAP: SELECT THE STAND, OR DOUBLEJET). WIDE-BODIES GET ON AND OFF THROUGH BOTH; THE AIRLINE",
        "  PAYS 25 % MORE FOR THE STAND AND LIKES THE AIRPORT BETTER.",
        "THAT GIVES THREE CLASSES OF STAND:",
        "  JETWAY   AT THE TERMINAL, WITH A BRIDGE: STAND FEE 3.00 PER SEAT.",
        "  CONTACT  AT THE TERMINAL, ON FOOT FROM A GROUND GATE: 1.60 PER SEAT.",
        "  REMOTE   OUT ON THE APRON, BY BUS FROM A GROUND GATE: 0.60 PER SEAT.",
        "EVERY CONTRACT SAYS WHICH CLASS THE AIRLINE WANTS (OPERATIONS > CONTRACTS). LOW-COST AND",
        "  REGIONAL AIRLINES ASK FOR REMOTE STANDS BECAUSE THEY ARE CHEAP.",
        "FOR EVERY VISIT THE AIRLINE PAYS FOR THE LANDING (BY WEIGHT), THE PASSENGERS, THE STAND, THE TIME ON IT AND",
        "  THE HANDLING (FINANCE > FEES, BANK). ON A WORSE STAND IT PAYS THE CHEAPER RATE AND GETS 3 PER SEAT FOR",
        "  EVERY CLASS DOWN AS COMPENSATION. A BETTER STAND THAN ASKED FOR BRINGS NOTHING EXTRA.",
        "# 9  AIRLINES, HUBS, NIGHTS AND PRIVATE AIRCRAFT",
        "EVERY AIRLINE HAS A RELATION WITH YOUR AIRPORT, FROM 0 TO 100 %. IT STARTS AT 50.",
        "IT GROWS WITH EVERY FLIGHT THAT LEAVES ON TIME, AND WITH LOW FEES. IT FALLS WHEN A FLIGHT IS LATE (THE",
        "  LATER THE WORSE), PASSENGERS ARE LEFT BEHIND, THE STAND IS WORSE THAN CONTRACTED, A FLIGHT HAS TO",
        "  DIVERT, FEES ARE HIGH, OR YOU END A CONTRACT.",
        "A GOOD RELATION MAKES AN AIRLINE ACCEPT HIGHER FEES. BELOW 20 % IT SIGNS NOTHING NEW, BELOW 10 % IT LEAVES.",
        "THE MARKET MOVES: 240 AIRLINES GO OVER THEIR OFFERS EVERY FEW HOURS (THOSE THAT FLY HERE MORE OFTEN). NEW",
        "  ROUTES APPEAR, OTHERS ARE TAKEN BACK, THE FLIGHTS A DAY GO UP OR DOWN. WITH A CONTRACT: FROM 55 % ON AN",
        "  AIRLINE MAY ASK FOR MORE FLIGHTS A DAY (YOU ANSWER WITHIN 12 HOURS), BELOW 45 % IT CUTS SOME BY ITSELF.",
        "HUB: FROM 80 % ON, WITH TWO CONTRACTS, 12 VISITS AND FEW DELAYS, AN AIRLINE ASKS TO MAKE THE AIRPORT ITS",
        "  HUB. IT PAYS FOR ITS BASE EVERY DAY, OFFERS BUSY ROUTES OF ITS OWN AND LEAVES AIRCRAFT OVERNIGHT.",
        "  BELOW 55 % IT GIVES THE HUB UP. AN AIRPORT CAN BE THE HUB OF TWO AIRLINES.",
        "NIGHT STOPS: AN AIRCRAFT COMES IN THE EVENING, SLEEPS ON THE STAND AND TAKES THE FIRST FLIGHT OUT. IT PAYS",
        "  FOR THE PARKING AND A NIGHT FEE. THE CREWS AND THE STAIRS LEAVE IT AND COME BACK BEFORE IT GOES.",
        "PRIVATE AIRCRAFT CALL IN ON THEIR OWN, FOR AN HOUR OR THE DAY, ON STANDS OF THEIR OWN (GENERAL AVIATION) AND -",
        "  IF YOU ALLOW IT - ON REMOTE AND CONTACT STANDS WHILE NO FLIGHT IS PLANNED THERE. A STAND NEEDS A TAXI PATH.",
        "  SOME ASK FOR A PLACE FOR THE DAY, THE NIGHT OR A FEW DAYS: SAY YES OR NO (OPERATIONS > PRIVATE JETS).",
        "# 10  THE OFFICES",
        "OPERATIONS (KEY O): CONTRACTS, AIRLINES, PRIVATE AIRCRAFT, THE SCHEDULE WITH CHANGES TO SINGLE FLIGHTS,",
        "  VEHICLES, RUNWAYS, WHERE PASSENGERS AND AIRCRAFT WAIT, AND THE OPERATING TIMES.",
        "FINANCE (KEY B): INCOME AND COSTS DAY BY DAY, WHAT EVERY AIRLINE BROUGHT IN, FUEL, FEES, THE BANK.",
        "STAFF (KEY H): CHECK-IN AGENTS, GATE AGENTS, SECURITY OFFICERS, BORDER POLICE, RAMP AGENTS,",
        "  DRIVERS, CABIN CLEANERS. EVERYBODY HIRED IS PAID ALL DAY. A DESK, LANE OR BOOTH WITHOUT ITS PEOPLE",
        "  STAYS CLOSED, A VEHICLE WITHOUT A DRIVER STAYS PARKED, AN AIRCRAFT WITHOUT A RAMP TEAM WAITS.",
        "  WITH AUTOMATIC HIRING ON, THERE IS ONE PERSON FOR EVERY POSITION - SAFE, BUT NOT CHEAP.",
        "WAGES PER DAY: CHECK-IN 700, GATE 700, SECURITY 800, POLICE 800, RAMP 750, DRIVER 750, CLEANER 600,",
        "  AND 1500 FOR EACH OF THE THREE MANAGERS. UPKEEP: A FORTIETH OF WHAT WAS BUILT A YEAR, 120 A DAY PER",
        "  VEHICLE, 0.12 PER M2 OF TERMINAL FLOOR.",
    };
    count = (int)(sizeof lines / sizeof lines[0]);
    return lines;
}

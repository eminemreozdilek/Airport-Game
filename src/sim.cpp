// sim.cpp - the taxi network, the runway rules and every phase of a flight.
// Turnaround services, vehicles, passengers and contracts are in sim_ground.cpp.
#include "sim.h"
#include "termnav.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <queue>

namespace {

const Airline kAirlines[8] = {
    {"BLUEWING", "BW", 0}, {"REDLINE AIR", "RL", 1}, {"ORANGE JET", "OJ", 2}, {"EMERALD", "EM", 3},
    {"VIOLET AIR", "VA", 4}, {"NORDSTAR", "NS", 5}, {"TEALSKY", "TS", 6}, {"SUNWAYS", "SW", 7},
};

const float kGlide = 0.0524f;        // 3 degree approach
const float kApproachDist = 9000;    // where an aircraft appears on final

float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
float towards(float cur, float tgt, float rate) { return cur + clampf(tgt - cur, -rate, rate); }

unsigned hmix(unsigned h, float v) {
    unsigned u;
    memcpy(&u, &v, 4);
    return h ^ (u + 0x9e3779b9u + (h << 6) + (h >> 2));
}

// Everything the operations depend on: when this changes, the taxi network is rebuilt.
unsigned hashAirport(const Airport& a) {
    unsigned h = 17;
    for (auto& r : a.runways) { h = hmix(h, r.a.x); h = hmix(h, r.a.y); h = hmix(h, r.b.x); h = hmix(h, r.b.y); h = hmix(h, r.width); }
    for (auto& p : a.paths) { for (auto& q : p.pts) { h = hmix(h, q.x); h = hmix(h, q.y); } h = hmix(h, (float)p.dir); }
    for (auto& s : a.stands) {
        h = hmix(h, s.pos.x); h = hmix(h, s.pos.y); h = hmix(h, s.rot); h = hmix(h, s.width); h = hmix(h, s.length);
        h = hmix(h, (float)s.use + 10 * (float)s.boarding); h = hmix(h, (float)s.gateId);
    }
    for (auto& v : a.vparks) { for (auto& q : v.pts) { h = hmix(h, q.x); h = hmix(h, q.y); } h = hmix(h, (float)v.kind); }
    for (auto& t : a.terminals) {
        h = hmix(h, (float)(termHash(t) & 0xffffff));   // outline, floors, zones, walls, objects
    }
    return h;
}

// A 180 degree turn on the runway: move to one side, swing round to the other, come back to the centreline.
void uturn(std::vector<Vec2>& pts, Vec2 V, Vec2 dirIn, float width) {
    Vec2 n = perp(dirIn);
    float off = width * 0.2f;
    pts.push_back(V - dirIn * 45.0f);
    pts.push_back(V - n * off);
    for (int a = 20; a <= 160; a += 20) {
        float t = rad((float)a);
        pts.push_back(V + (dirIn * sinf(t) - n * cosf(t)) * off);
    }
    pts.push_back(V + n * off);
    pts.push_back(V - dirIn * 45.0f);
}

}  // namespace

const char* phaseName(Phase p) {
    switch (p) {
        case Phase::Scheduled: return "SCHEDULED";
        case Phase::Holding: return "HOLDING";
        case Phase::Approach: return "FINAL";
        case Phase::GoAround: return "GO-AROUND";
        case Phase::Rollout: return "LANDED";
        case Phase::TaxiIn: return "TAXI IN";
        case Phase::Parked: return "ON STAND";
        case Phase::PushWait: return "READY";
        case Phase::Pushback: return "PUSHBACK";
        case Phase::StartUp: return "START-UP";
        case Phase::TaxiOut: return "TAXI OUT";
        case Phase::HoldShort: return "HOLD SHORT";
        case Phase::LineUp: return "LINE UP";
        case Phase::Takeoff: return "TAKE-OFF";
        case Phase::Climb: return "DEPARTED";
        case Phase::Done: return "GONE";
        default: return "CANCELLED";
    }
}

const Airline& Sim::airline(int i) { return kAirlines[((i % 8) + 8) % 8]; }

Sim::Sim() {
    buildMarket();
    for (int i = 0; i < OT_COUNT; i++) opt[i] = optDef(i).def;
    for (int i = 0; i < SR_COUNT; i++) hired[i] = 0;
    for (int k = 0; k < V_KINDS; k++) fleet[k] = 0;
}

float Sim::speed() const {
    static const float k[] = {1, 2, 5, 15, 60};
    return k[std::max(0, std::min(speedIdx, 4))];
}
void Sim::faster() { speedIdx = std::min(4, speedIdx + 1); }
void Sim::slower() { speedIdx = std::max(0, speedIdx - 1); }

unsigned Sim::rnd() {
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return rng;
}
float Sim::frand() { return (rnd() & 0xffffff) / 16777216.0f; }

std::string Sim::hhmm(double t) {
    int m = (int)(t / 60.0);
    char b[16];
    snprintf(b, sizeof b, "%02d:%02d", (m / 60) % 24, m % 60);
    return b;
}
std::string Sim::clockText() const {
    char b[48];
    int s = (int)now;
    snprintf(b, sizeof b, "DAY %d  %02d:%02d:%02d", s / 86400 + 1, (s / 3600) % 24, (s / 60) % 60, s % 60);
    return b;
}

// ---------------------------------------------------------------- set-up

void Sim::attach(const Airport* a, const std::string& savePath) {
    bool first = ap == nullptr;
    ap = a;
    if (first) {
        savePath_ = savePath.empty() ? "" : savePath + ".ops";
        loadState();
    }
    unsigned h = hashAirport(*a);
    if (first || h != sig) {
        sig = h;
        reset();
    }
}

void Sim::reset() {
    flights.clear();
    streams.clear();
    vehicles.clear();
    buildGraph();
    standServe.assign(ap->stands.size(), 0);
    for (size_t i = 0; i < ap->stands.size(); i++) standServe[i] = (signed char)ap->standServes(ap->stands[i]);
    buildVehicles();
    paxReset();
    mgmtReset();
    rwyLock.assign(ap->runways.size(), -1);
    rwyLastRelease.assign(ap->runways.size(), -1e9);
    activeRwy = -1;
    chooseRunway();
    planVer_++;
    if (!starterDone) {
        // the first airlines sign on their own, as many as the stands can take: a mix of them, the
        // ones that get the stand they ask for first
        int airlineStands = 0, perDay = 0;
        for (auto& s : ap->stands) if (s.use == 0) airlineStands++;
        std::vector<std::pair<unsigned, int>> order;
        for (size_t i = 0; i < offers.size(); i++) {
            unsigned h = 2166136261u;
            for (char c : offers[i].key) h = (h ^ (unsigned char)c) * 16777619u;
            order.push_back({h, (int)i});
        }
        std::sort(order.begin(), order.end());
        for (int pass = 0; pass < 2; pass++)
            for (auto& e : order) {
                int i = e.second, conf = 0, down = 0;
                if (perDay >= airlineStands * 7 || offers[i].active) continue;
                if (!offerProblem(i, &conf, &down).empty() || conf > 0 || (pass == 0 && down > 0)) continue;
                offers[i].active = true;
                planVer_++;
                perDay += offers[i].perDay;
                starterDone = true;
            }
        if (starterDone) saveState();
    }
    flights.clear();
    nextFlight = 1;
    plannedDay = -1;
    lastGA = now - 400;
    lastWind = now;
}

int Sim::nodeAt(Vec2 p, float tol, bool create) {
    for (size_t i = 0; i < nodes.size(); i++) if (dist(nodes[i].p, p) <= tol) return (int)i;
    if (!create) return -1;
    Node n;
    n.p = p;
    nodes.push_back(n);
    return (int)nodes.size() - 1;
}

void Sim::buildGraph() {
    nodes.clear();
    edges.clear();
    for (auto& p : ap->paths) {
        if (p.pts.size() < 2) continue;
        Edge e;
        e.a = nodeAt(p.pts.front(), 2.0f, true);
        e.b = nodeAt(p.pts.back(), 2.0f, true);
        if (e.a == e.b) continue;
        e.pts = p.pts;
        e.len = p.length();
        e.dir = p.dir;
        e.width = p.width;
        e.name = p.name;
        nodes[e.a].edges.push_back((int)edges.size());
        nodes[e.b].edges.push_back((int)edges.size());
        edges.push_back(e);
    }
    // runways: every taxi node on the centreline, plus the two ends, chained along the runway
    for (size_t ri = 0; ri < ap->runways.size(); ri++) {
        const Runway& r = ap->runways[ri];
        float L = r.length();
        if (L < 50) continue;
        std::vector<int> on;
        for (size_t i = 0; i < nodes.size(); i++) {
            float t = 0;
            if (distPointSeg(nodes[i].p, r.a, r.b, &t) < 3.0f) { nodes[i].rwy = (int)ri; nodes[i].rwyU = t * L; on.push_back((int)i); }
        }
        if (on.empty()) continue;
        for (Vec2 end : {r.a, r.b}) {
            int n = nodeAt(end, 3.0f, true);
            if (nodes[n].rwy != (int)ri) { nodes[n].rwy = (int)ri; nodes[n].rwyU = dist(end, r.a); on.push_back(n); }
        }
        std::sort(on.begin(), on.end(), [&](int a, int b) { return nodes[a].rwyU < nodes[b].rwyU; });
        for (size_t k = 0; k + 1 < on.size(); k++) {
            Edge e;
            e.a = on[k];
            e.b = on[k + 1];
            e.pts = {nodes[e.a].p, nodes[e.b].p};
            e.len = dist(nodes[e.a].p, nodes[e.b].p);
            e.rwy = (int)ri;
            e.width = r.width;
            e.name = "RWY";
            if (e.len < 0.5f) continue;
            nodes[e.a].edges.push_back((int)edges.size());
            nodes[e.b].edges.push_back((int)edges.size());
            edges.push_back(e);
        }
    }
    standNode.assign(ap->stands.size(), -1);
    for (size_t i = 0; i < ap->stands.size(); i++) {
        int n = nodeAt(ap->stands[i].entrance(), 2.5f, false);
        standNode[i] = n;
        if (n >= 0) nodes[n].stand = (int)i;
    }
    // How wide an aircraft may be to reach each stand: over the taxi paths from a runway, the route
    // whose narrowest piece is widest.
    std::vector<float> wide(nodes.size(), 0);
    std::priority_queue<std::pair<float, int>> q;
    for (size_t n = 0; n < nodes.size(); n++)
        if (nodes[n].rwy >= 0) { wide[n] = 1e9f; q.push({1e9f, (int)n}); }
    while (!q.empty()) {
        auto cur = q.top();
        q.pop();
        int u = cur.second;
        if (cur.first < wide[u]) continue;
        if (nodes[u].stand >= 0) continue;   // nobody taxies on through a stand
        for (int ei : nodes[u].edges) {
            const Edge& e = edges[ei];
            if (e.rwy >= 0) continue;
            int v = e.a == u ? e.b : e.a;
            float w = std::min(cur.first, e.width);
            if (w > wide[v]) { wide[v] = w; q.push({w, v}); }
        }
    }
    standPathW.assign(ap->stands.size(), 0);
    for (size_t i = 0; i < ap->stands.size(); i++)
        if (standNode[i] >= 0) standPathW[i] = std::min(wide[standNode[i]], 999.0f);
}

std::string Sim::graphReport() const {
    int connected = 0;
    std::string missing;
    for (size_t i = 0; i < standNode.size(); i++) {
        bool ok = false;
        if (standNode[i] >= 0)
            for (size_t n = 0; n < nodes.size() && !ok; n++)
                if (nodes[n].rwy >= 0) {
                    bool exit = false;
                    for (int e : nodes[n].edges) if (edges[e].rwy < 0) exit = true;
                    std::vector<RouteStep> r;
                    if (exit && findRoute((int)n, standNode[i], r)) ok = true;
                }
        if (ok) connected++;
        else missing += (missing.empty() ? "" : ", ") + ap->stands[i].name;
    }
    char b[160];
    snprintf(b, sizeof b, "%d OF %d STANDS HAVE A TAXI ROUTE TO A RUNWAY", connected, (int)standNode.size());
    std::string out = b;
    if (!missing.empty()) out += "   NOT CONNECTED: " + missing;
    return out;
}

// Shortest way through the taxi network. One-way paths are respected; other stands are not driven through.
bool Sim::findRoute(int from, int to, std::vector<RouteStep>& out, float* len, int banEdge, float minWidth) const {
    out.clear();
    if (from < 0 || to < 0) return false;
    if (from == to) { if (len) *len = 0; return true; }
    size_t N = nodes.size();
    std::vector<float> best(N, 1e18f);
    std::vector<int> viaEdge(N, -1), viaNode(N, -1);
    typedef std::pair<float, int> QI;
    std::priority_queue<QI, std::vector<QI>, std::greater<QI>> q;
    best[from] = 0;
    q.push({0, from});
    while (!q.empty()) {
        QI cur = q.top();
        q.pop();
        int u = cur.second;
        if (cur.first > best[u]) continue;
        if (u == to) break;
        for (int ei : nodes[u].edges) {
            if (ei == banEdge) continue;
            const Edge& e = edges[ei];
            if (e.rwy < 0 && e.width + 0.01f < minWidth) continue;   // too narrow for this aircraft
            bool fwd = e.a == u;
            if (e.dir == 1 && !fwd) continue;
            if (e.dir == 2 && fwd) continue;
            int v = fwd ? e.b : e.a;
            float c = e.len * (e.rwy >= 0 ? 1.6f : 1.0f);
            if (nodes[v].stand >= 0 && v != to) c += 5000;
            if (best[u] + c < best[v]) {
                best[v] = best[u] + c;
                viaEdge[v] = ei;
                viaNode[v] = u;
                q.push({best[v], v});
            }
        }
    }
    if (best[to] > 1e17f) return false;
    float total = 0;
    for (int n = to; n != from; n = viaNode[n]) {
        const Edge& e = edges[viaEdge[n]];
        out.push_back({viaEdge[n], e.b == n, 0});
        total += e.len;
    }
    std::reverse(out.begin(), out.end());
    if (len) *len = total;
    return true;
}

// Two aircraft may share a taxi path in the same direction, never head-on. Returns the id of a
// flight whose reserved route uses one of these edges the other way (or needs it exclusively).
int Sim::routeConflict(const std::vector<RouteStep>& r, int self, int excl) const {
    for (auto& g : flights) {
        if (g.id == self) continue;
        for (auto& st : r) if (g.exclEdge >= 0 && st.edge == g.exclEdge) return g.id;
        for (size_t k = (size_t)std::max(0, g.routeIdx); k < g.route.size(); k++) {
            const RouteStep& gs = g.route[k];
            if (excl >= 0 && gs.edge == excl) return g.id;
            if (edges[gs.edge].rwy >= 0) continue;   // runways are protected by the runway rule
            for (auto& st : r) if (st.edge == gs.edge && st.fwd != gs.fwd) return g.id;
        }
        if (excl >= 0 && g.exclEdge == excl) return g.id;
    }
    return -1;
}

// A departure that has been ready for a while and still cannot leave its stand because arrivals keep
// coming the other way gets its turn: no new arrival is routed against the way it will take.
int Sim::starvedConflict(const std::vector<RouteStep>& r, int self) const {
    for (auto& g : flights) {
        if (g.id == self || g.airline < 0 || g.ph != Phase::PushWait || g.pushFrom <= 0 || now - g.pushFrom < 360) continue;   // airliners only
        DepPlan dp;
        if (!departPlan(g, dp)) continue;
        for (auto& st : r) {
            if (edges[st.edge].rwy >= 0) continue;
            if (st.edge == dp.altEdge) return g.id;
            for (auto& ds : dp.best) if (ds.edge == st.edge && ds.fwd != st.fwd) return g.id;
        }
    }
    return -1;
}

std::string Sim::routeNames(const std::vector<RouteStep>& r) const {
    std::string out, last;
    for (auto& st : r) {
        const std::string& n = edges[st.edge].name;
        if (n == last) continue;
        last = n;
        out += (out.empty() ? "" : " ") + n;
    }
    return out;
}

int Sim::standIndex(int standId) const {
    for (size_t i = 0; i < ap->stands.size(); i++) if (ap->stands[i].id == standId) return (int)i;
    return -1;
}

bool Sim::standFits(const Stand& s, const AircraftInfo* ac, const Offer* o) const {
    if (!aircraftFitsStand(ac, s.width, s.length)) return false;
    size_t idx = (size_t)(&s - ap->stands.data());
    if (idx < standPathW.size() && standNode[idx] >= 0 && standPathW[idx] + 0.01f < taxiWidthNeed(ac->code)) return false;   // the way there is too narrow
    if (o) {
        if (s.use != 0) return false;
        // international flights only at international gates, domestic ones only at the others (a
        // bridge to one gate of each takes both); a stand without any gate takes domestic flights
        size_t si = (size_t)(&s - ap->stands.data());
        int serve = si < standServe.size() && standServe[si] ? standServe[si] : 1;
        if (!(serve & (o->intl ? 2 : 1))) return false;
    } else if (s.use != 1) return false;
    return true;
}

const Flight* Sim::standHolder(int standId, int except) const {
    for (auto& g : flights) {
        if (g.id == except || g.stand != standId) continue;
        if (g.ph == Phase::Approach || g.ph == Phase::GoAround || g.ph == Phase::Rollout || g.ph == Phase::TaxiIn ||
            g.ph == Phase::Parked || g.ph == Phase::PushWait) return &g;
    }
    return nullptr;
}

const Flight* Sim::flightOnStand(int standId) const {
    for (auto& g : flights)
        if (g.stand == standId && (g.ph == Phase::Parked || g.ph == Phase::PushWait)) return &g;
    return nullptr;
}

const Flight* Sim::flightById(int id) const {
    for (auto& g : flights) if (g.id == id) return &g;
    return nullptr;
}

// How well a stand suits an airline that asked for a class: the class it wants first (the smallest
// stand that fits), then a better class (the airline still pays only for what it asked), and only
// then a worse one - that costs the airport a compensation.
float standScore(const Stand& s, int want) {
    float sc = s.width * s.length;
    int c = s.cls();
    if (want >= 0) {
        if (c > want) sc += 40000.0f * (float)(c - want);
        else if (c < want) sc += 9000.0f * (float)(want - c);
    }
    return sc;
}

// The planner's stand choices, best first: stands of the right use that the aircraft fits, that
// have a taxi route and are free for the whole stay plus the buffers.
void Sim::standChoices(const Flight& f, bool nowFree, std::vector<int>& out) const {
    out.clear();
    const Offer* o = f.offer >= 0 ? &offers[f.offer] : nullptr;
    std::vector<std::pair<float, int>> c;
    double before = opt[OT_BUFBEFORE] * 60.0, after = opt[OT_BUFAFTER] * 60.0;
    for (size_t i = 0; i < ap->stands.size(); i++) {
        const Stand& s = ap->stands[i];
        if (standNode[i] < 0 || !standFits(s, f.ac, o)) continue;
        if (nowFree && standHolder(s.id, f.id)) continue;
        bool clash = false;
        double a0 = (nowFree ? now : f.sta) - before, a1 = (nowFree ? std::max(f.sdt, now + (f.sdt - f.sta)) : f.sdt) + after;
        for (auto& g : flights) {
            if (g.id == f.id || g.stand != s.id || g.ph == Phase::Done || g.ph == Phase::Cancelled) continue;
            if (g.ph >= Phase::Pushback) continue;
            if (a0 < g.sdt + after && g.sta - before < a1) { clash = true; break; }
        }
        if (clash) continue;
        c.push_back({standScore(s, o ? o->want : -1) - (s.id == f.stand ? 5000.0f : 0.0f), s.id});   // keep the planned stand when it is still good
    }
    std::sort(c.begin(), c.end());
    for (auto& e : c) out.push_back(e.second);
}

int Sim::pickStand(const Flight& f, bool nowFree) const {
    std::vector<int> c;
    standChoices(f, nowFree, c);
    return c.empty() ? -1 : c[0];
}

int Sim::standsOfClass(int cls, bool intl) const {
    int n = 0;
    for (size_t i = 0; i < ap->stands.size(); i++)
        if (ap->stands[i].use == 0 && ap->stands[i].cls() == cls && (i < standServe.size() && standServe[i] ? standServe[i] : 1) & (intl ? 2 : 1)) n++;
    return n;
}

// When the aircraft on a stand will have left it (pushed clear).
double Sim::offEst(const Flight& d) const {
    if (d.ph == Phase::PushWait) return now + 120;
    if (d.ph != Phase::Parked) return 1e18;
    return std::max(d.sdt - 90, now + (d.doorsClosed ? 45.0 : 200.0)) + 120;
}

void Sim::runwayGeom(int ri, int dir, Vec2& thr, Vec2& d, float& len) const {
    const Runway& r = ap->runways[ri];
    len = r.length();
    if (dir == 0) { thr = r.a; d = r.dir(); }
    else { thr = r.b; d = r.dir() * -1.0f; }
}

bool Sim::runwayUsable(int ri) const {
    for (auto& n : nodes)
        if (n.rwy == ri)
            for (int e : n.edges) if (edges[e].rwy < 0) return true;
    return false;
}

std::string Sim::runwayName() const {
    if (activeRwy < 0) return "NO RUNWAY";
    Vec2 t, d;
    float l;
    runwayGeom(activeRwy, activeDir, t, d, l);
    int num = (int)std::lround(headingOf(d) / 10.0f);
    if (num <= 0) num = 36;
    char b[16];
    snprintf(b, sizeof b, "RWY %02d", num);
    return b;
}

// Aircraft land and take off into the wind. The runway is only changed while nobody is using it.
void Sim::chooseRunway() {
    Vec2 from = dirOfHeading(windDir);
    int bestR = -1, bestD = 0;
    float bestHead = -1e9f, curHead = -1e9f;
    for (size_t ri = 0; ri < ap->runways.size(); ri++) {
        if (!runwayUsable((int)ri)) continue;
        for (int dir = 0; dir < 2; dir++) {
            Vec2 t, d;
            float l;
            runwayGeom((int)ri, dir, t, d, l);
            float head = dot(from, d) * windSpd + l * 0.0004f;
            if ((int)ri == activeRwy && dir == activeDir) curHead = head;
            if (head > bestHead) { bestHead = head; bestR = (int)ri; bestD = dir; }
        }
    }
    if (bestR < 0) { activeRwy = -1; return; }
    if (activeRwy >= 0 && curHead > -1e8f) {
        if (bestHead - curHead < 2.5f) return;
        for (auto& f : flights)
            if (f.ph == Phase::Approach || f.ph == Phase::GoAround || f.ph == Phase::Rollout || (f.ph >= Phase::Pushback && f.ph <= Phase::Takeoff)) return;
    }
    activeRwy = bestR;
    activeDir = bestD;
}

// ---------------------------------------------------------------- the schedule planner

void Sim::planDay(int day, bool first) {
    plannedDay = day;
    double base = day * 86400.0;
    first = first && warm_;
    warm_ = false;
    if (first) {
        // Operations start with every stand occupied: aircraft that are already unloaded and are
        // now fuelled, loaded and boarded with a full cabin. They leave one after the other.
        std::vector<int> act;
        for (size_t i = 0; i < offers.size(); i++) if (offers[i].active && aircraftById(offers[i].type)) act.push_back((int)i);
        int k = 0;
        for (size_t si = 0; si < ap->stands.size(); si++) {
            const Stand& s = ap->stands[si];
            if (standNode[si] < 0) continue;
            Flight f;
            if (s.use == 0) {
                int pick = -1;
                for (size_t t = 0; t < act.size() && pick < 0; t++) {
                    int oi = act[(si * 3 + t) % act.size()];
                    if (standFits(s, aircraftById(offers[oi].type), &offers[oi])) pick = oi;
                }
                if (pick < 0) continue;
                f.offer = pick;
                f.airline = offers[pick].airline;
                f.ac = aircraftById(offers[pick].type);
                f.livery = kAirlines[f.airline].livery;
                char b[24];
                snprintf(b, sizeof b, "%s%d", kAirlines[f.airline].code, 900 + (int)si);
                f.call = b;
            } else if (!gaSetup(f, s)) continue;
            f.id = nextFlight++;
            f.stand = s.id;
            f.sta = now - 1500;
            f.sdt = now + 780 + 300.0 * k++;
            f.ph = Phase::Parked;
            f.pose.pos = s.parkPos(f.ac->L);
            f.pose.rot = s.rot;
            f.tPark = f.tSvc = now - 1500;
            f.ramp = true;
            f.sta0 = f.sta;
            f.sdt0 = f.sdt;
            f.stand0 = s.id;
            flightNumbers(f);
            f.paxIn = 0;
            f.deb = 0;
            f.debTotal = 0;
            f.bagOff = f.clean = 1;
            f.crewOff = true;
            f.bagsOut = true;
            f.tBags = f.tDebEnd = now - 900;
            if (s.boarding == Boarding::Jetway && jetGeom(*ap, s, f.ac).ok) { f.bridge = 1; f.connected = true; }
            f.status = "ON STAND";
            flights.push_back(f);
        }
    }
    std::vector<Flight> add;
    // an airport that has just been opened gets its first arrivals three quarters of an hour later
    double minSta = first ? now : std::max(now + 420, openAt_ + 2700.0);
    for (size_t i = 0; i < offers.size(); i++) {
        const Offer& o = offers[i];
        if (!o.active) continue;
        const AircraftInfo* ac = aircraftById(o.type);
        if (!ac) continue;
        for (int k = 0; k < o.perDay; k++) {
            double m = offerSlotMinute(o, (int)i, k);
            Flight f;
            f.sta = f.sta0 = base + m * 60;
            f.sdt = f.sdt0 = f.sta + o.stayMin * 60.0;
            if (f.sta <= minSta) continue;
            f.airline = o.airline;
            f.offer = (int)i;
            f.ac = ac;
            f.livery = kAirlines[o.airline].livery;
            char b[24];
            snprintf(b, sizeof b, "%s%d", kAirlines[o.airline].code, 100 + (int)i * 20 + k);
            f.call = b;
            add.push_back(f);
        }
    }
    std::sort(add.begin(), add.end(), [](const Flight& a, const Flight& b) { return a.sta < b.sta; });
    for (auto& f : add) {
        f.id = nextFlight++;
        flightNumbers(f);
        f.stand = f.stand0 = pickStand(f, false);
        if (f.stand < 0) f.note = "PLANNER: NO STAND FREE IN THIS SLOT - A STAND IS ASSIGNED ON ARRIVAL";
        else {
            int c = ap->stands[standIndex(f.stand)].cls(), want = offers[f.offer].want;
            if (c > want) f.note = std::string("PLANNER: NO ") + standClassName(want) + " STAND FREE IN THIS SLOT - PLANNED ON A " + standClassName(c) + " STAND";
        }
        flights.push_back(f);
    }
}

// ---------------------------------------------------------------- paths on the ground

void Sim::finishPath(Flight& f, float w) {
    size_t n = f.path.size();
    f.cum.assign(n, 0);
    for (size_t i = 1; i < n; i++) f.cum[i] = f.cum[i - 1] + dist(f.path[i - 1], f.path[i]);
    f.vlim.assign(n, 99);
    for (size_t i = 1; i + 1 < n; i++) {
        Vec2 a = f.path[i] - f.path[i - 1], b = f.path[i + 1] - f.path[i];
        float la = len(a), lb = len(b);
        if (la < 0.05f || lb < 0.05f) continue;
        float th = fabsf(atan2f(cross(a, b), dot(a, b)));
        if (th < 0.05f) continue;
        float R = std::min(la, lb) / (2 * tanf(std::min(th, 3.0f) * 0.5f));
        R = std::max(6.0f, std::min(R, 2 * w / th));
        f.vlim[i] = std::max(2.5f, sqrtf(1.1f * R));
    }
    f.segV.resize(n > 0 ? n - 1 : 0, 12);
    f.sStop = n ? f.cum.back() - w : 0;
}

Vec2 Sim::pathPoint(const Flight& f, float s) const {
    size_t n = f.path.size();
    if (n == 0) return f.pose.pos;
    if (s <= 0) return f.path[0];
    if (s >= f.cum.back()) return f.path[n - 1];
    size_t i = 1;
    while (i + 1 < n && f.cum[i] < s) i++;
    float seg = f.cum[i] - f.cum[i - 1];
    return lerp(f.path[i - 1], f.path[i], seg > 1e-4f ? (s - f.cum[i - 1]) / seg : 0.0f);
}

void Sim::placeOnPath(Flight& f) {
    float w = 0.25f * f.ac->L;
    Vec2 a = pathPoint(f, f.s - w), b = pathPoint(f, f.s + w);
    f.pose.pos = (a + b) * 0.5f;
    if (dist(a, b) > 0.01f) f.pose.rot = atan2f(b.y - a.y, b.x - a.x) + (f.reverse ? kPi : 0.0f);
}

void Sim::setWait(Flight& f, const std::string& w) {
    if (f.wait != w) { f.wait = w; f.waitSince = now; }
}

void Sim::releaseAll(Flight& f) {
    for (auto& n : nodes) if (n.owner == f.id) n.owner = -1;
    f.nodes.clear();
    f.route.clear();
    f.routeIdx = 0;
    f.exclEdge = -1;
}

bool Sim::onGround(const Flight& f) const {
    return f.ph >= Phase::Rollout && f.ph <= Phase::Takeoff;
}
bool Sim::visible(const Flight& f) const {
    return f.ph >= Phase::Approach && f.ph <= Phase::Climb;
}

// Moves an aircraft along its path: it slows for bends, takes taxi junctions one aircraft at a
// time (first come, first served), keeps its distance behind traffic, and stops at sStop.
void Sim::follow(Flight& f, float h, float vmax, float brake) {
    float L = f.ac->L, w = 0.25f * L;
    float stop = f.sStop;
    std::string why;
    float bd = f.v * f.v / (2 * brake);

    for (auto& ev : f.nodes) {
        if (ev.passed) continue;
        if (f.s > ev.s + L * 0.5f + 15) {
            if (nodes[ev.node].owner == f.id) nodes[ev.node].owner = -1;
            ev.passed = true;
            continue;
        }
        if (ev.locked) continue;
        if (ev.s - f.s > bd + L * 0.5f + 70) break;
        int& own = nodes[ev.node].owner;
        const Flight* o = own >= 0 ? flightById(own) : nullptr;
        if (!o || own == f.id) { own = f.id; ev.locked = true; continue; }
        // wait short of the junction by more than half the other's wingspan: its wingtips sweep
        // that far to the side when it crosses
        float lim = ev.s - (L * 0.5f + std::max(24.0f, o->ac->span * 0.5f + 12.0f));
        if (lim < stop) { stop = std::max(lim, f.s); why = "GIVING WAY TO " + o->call + " AT A TAXI JUNCTION"; }
        break;
    }
    for (auto& g : flights) {
        if (g.id == f.id || !onGround(g) || g.ph == Phase::Parked || g.ph == Phase::PushWait) continue;
        if (dist(g.pose.pos, f.pose.pos) > bd + L + std::max(g.ac->L, g.ac->span) + 120) continue;
        float radius = std::max(g.ac->L, g.ac->span) * 0.5f + 10;   // its tail or its wingtips
        for (float u = f.s + L * 0.5f; u < f.s + L * 0.5f + bd + 45; u += 5) {
            if (dist(pathPoint(f, u), g.pose.pos) >= radius) continue;
            bool close = u < f.s + L * 0.5f + 14;
            // two aircraft stopped for each other: the earlier flight number goes first
            if (!close && g.v < 0.1f && !g.wait.empty() && f.id < g.id && g.wait.find(f.call) != std::string::npos) break;
            float lim = u - L * 0.5f - 18;
            if (lim < stop) { stop = std::max(lim, f.s); why = "BEHIND " + g.call + " ON THE TAXI PATH"; }
            break;
        }
    }

    float allowed = vmax;
    size_t n = f.path.size();
    for (size_t i = 1; i < n; i++) {
        if (f.cum[i] < f.s - w) continue;
        // speed limit of the path section between i-1 and i
        if (i - 1 < f.segV.size()) {
            float d = std::max(0.0f, f.cum[i - 1] - f.s);
            allowed = std::min(allowed, sqrtf(f.segV[i - 1] * f.segV[i - 1] + 2 * brake * 0.8f * d));
        }
        if (f.vlim[i] < 90) {
            float d = std::max(0.0f, f.cum[i] - w - f.s);
            allowed = std::min(allowed, sqrtf(f.vlim[i] * f.vlim[i] + 2 * brake * 0.8f * d));
        }
        if (f.cum[i] > f.s + bd + w + 60) break;
    }
    float ds = stop - f.s;
    allowed = ds < 0.2f ? 0.0f : std::min(allowed, sqrtf(2 * brake * 0.8f * ds));
    f.v += clampf(allowed - f.v, -brake * 1.3f * h, 0.7f * h);
    if (f.v < 0) f.v = 0;
    f.s = std::min(f.s + f.v * h, std::max(stop, f.s));
    while (f.routeIdx < (int)f.route.size() && f.s > f.route[f.routeIdx].sEnd + L * 0.5f) f.routeIdx++;
    if (f.v < 0.05f && !why.empty()) setWait(f, why);
    else if (f.v > 0.5f) f.wait.clear();
    placeOnPath(f);
}

// ---------------------------------------------------------------- arrival

// Works out where the aircraft leaves the runway and how it taxies to its stand. With commit it
// also reserves that route and builds the path. Returns false (with f.wait set) when it cannot.
bool Sim::planArrival(Flight& f, bool commit, const Flight* holder, bool* noHold) {
    if (noHold) *noHold = false;
    int si = standIndex(f.stand);
    if (si < 0 || standNode[si] < 0) { setWait(f, "STAND HAS NO TAXI PATH"); return false; }
    int ri = activeRwy, sn = standNode[si];
    Vec2 T, d;
    float Lr;
    runwayGeom(ri, activeDir, T, d, Lr);
    const Runway& rw = ap->runways[ri];
    const Stand& st = ap->stands[si];
    float L = f.ac->L, w = 0.25f * L;
    float aim = std::min(300.0f, 0.2f * Lr), td = aim + std::min(220.0f, 0.1f * Lr);
    float vtd = f.ac->vapp * 0.95f;

    struct Cand { int node; float c; std::vector<RouteStep> r; float decel; bool back; float stopC; };
    std::vector<Cand> all, order;
    for (size_t n = 0; n < nodes.size(); n++) {
        if (nodes[n].rwy != ri) continue;
        bool exit = false;
        for (int e : nodes[n].edges) if (edges[e].rwy < 0) exit = true;
        if (!exit) continue;
        Cand c;
        c.node = (int)n;
        c.c = dot(nodes[n].p - T, d);
        c.back = false;
        c.decel = 2;
        c.stopC = 0;
        if (findRoute((int)n, sn, c.r, nullptr, -1, taxiWidthNeed(f.ac->code))) all.push_back(c);
    }
    if (all.empty()) { setWait(f, "NO TAXI ROUTE FROM THE RUNWAY TO STAND " + st.name); return false; }
    std::sort(all.begin(), all.end(), [](const Cand& a, const Cand& b) { return a.c < b.c; });
    // the first exit ahead that normal braking reaches; then harder braking; then stop, turn round and taxi back
    auto needDecel = [&](float c) { return (vtd * vtd - 81) / (2 * std::max(60.0f, c - td - 50)); };
    for (auto& c : all) if (c.c > td + 120 && needDecel(c.c) <= 3.0f) { c.decel = clampf(needDecel(c.c), 1.8f, 3.0f); order.push_back(c); }
    for (int k = (int)all.size() - 1; k >= 0; k--)
        if (all[k].c > td + 120 && needDecel(all[k].c) > 3.0f && needDecel(all[k].c) <= 4.4f) { all[k].decel = needDecel(all[k].c); order.push_back(all[k]); }
    float stopC = std::min(Lr - 70, td + vtd * vtd / (2 * 2.4f) + 40);
    for (int k = (int)all.size() - 1; k >= 0 && order.empty(); k--)   // only where no exit lies ahead
        if (all[k].c < stopC - 60) {
            Cand c = all[k];
            c.back = true;
            c.stopC = stopC;
            c.decel = clampf(vtd * vtd / (2 * std::max(100.0f, stopC - td - 30)), 2.0f, 4.5f);
            order.push_back(c);
        }
    const Cand* pick = nullptr;
    int blocker = -1;
    bool turn = false;
    for (auto& c : order) {
        int g = routeConflict(c.r, f.id, -1);
        bool t = false;
        if (g < 0) { g = starvedConflict(c.r, f.id); t = g >= 0; }
        if (g < 0) { pick = &c; break; }
        if (blocker < 0) { blocker = g; turn = t; }
    }
    if (!pick) {
        const Flight* g = flightById(blocker);
        setWait(f, order.empty() ? "RUNWAY TOO SHORT TO STOP"
                   : turn ? "TAXI ROUTE TO " + st.name + " IS KEPT FREE: " + (g ? g->call : "A DEPARTURE") + " HAS WAITED LONG ENOUGH TO PUSH BACK"
                          : "TAXI ROUTE TO " + st.name + " IS IN USE THE OTHER WAY BY " + (g ? g->call : "TRAFFIC"));
        return false;
    }
    int hold = -1;
    if (holder) {   // the stand is still occupied: is there a place to wait on the ground?
        hold = holdStep(f, pick->r, *holder);
        if (hold < 0) {
            if (noHold) *noHold = true;
            setWait(f, "STAND " + st.name + " STILL OCCUPIED BY " + holder->call + " - NO ROOM TO WAIT FOR IT ON THE GROUND");
            return false;
        }
    }
    if (!commit) return true;

    f.rwy = ri;
    f.rwyDir = activeDir;
    {   // how long it will need the runway
        float dec = pick->decel, toExit = (pick->back ? pick->stopC : pick->c) - td;
        float brakeDist = (vtd * vtd - 196) / (2 * dec);
        double roll = (vtd - 14) / dec + std::max(0.0f, toExit - brakeDist) / 14.0 + 14;
        if (pick->back) roll = vtd / dec + 30 + (pick->stopC - pick->c) / 12.0 + 16;
        f.tRwyFree = now + (kApproachDist + 220) / (f.ac->vapp + 6.0) + roll;
    }
    f.rollDecel = pick->decel;
    f.backtrack = pick->back;
    f.route = pick->r;
    f.routeIdx = 0;
    f.exclEdge = -1;
    f.nodes.clear();
    f.reverse = false;
    f.path.clear();
    std::vector<float> sv;
    auto add = [&](Vec2 p, float v) {
        if (!f.path.empty() && dist(f.path.back(), p) < 0.3f) return;
        if (!f.path.empty()) sv.push_back(v);
        f.path.push_back(p);
    };
    Vec2 tdPt = T + d * td;
    add(tdPt - d * w, 99);
    add(tdPt, 99);
    if (pick->back) {
        std::vector<Vec2> u;
        uturn(u, T + d * pick->stopC, d, rw.width);
        for (size_t k = 0; k < u.size(); k++) add(u[k], k == 0 ? 99.0f : 8.0f);
        add(nodes[pick->node].p, 15);
    } else add(nodes[pick->node].p, 99);
    f.nodes.push_back({pick->node, (float)(f.path.size() - 1)});
    float taxiV = f.ac->code >= 'D' ? 10.0f : 12.0f;
    int cur = pick->node;
    for (auto& rs : f.route) {
        const Edge& e = edges[rs.edge];
        int nxt = rs.fwd ? e.b : e.a;
        float v = e.rwy >= 0 ? 15.0f : (nodes[nxt].stand >= 0 || e.width < 16) ? 7.0f : taxiV;
        if (rs.fwd) for (size_t k = 1; k < e.pts.size(); k++) add(e.pts[k], v);
        else for (int k = (int)e.pts.size() - 2; k >= 0; k--) add(e.pts[k], v);
        rs.sEnd = (float)(f.path.size() - 1);
        f.nodes.push_back({nxt, (float)(f.path.size() - 1)});
        cur = nxt;
    }
    (void)cur;
    add(st.parkPos(L), 4);   // nose to the stop line at the front of the stand
    add(st.parkPos(L) + st.nose() * w, 4);
    finishPath(f, w);
    for (size_t i = 0; i < sv.size() && i < f.segV.size(); i++) f.segV[i] = sv[i];
    for (auto& rs : f.route) rs.sEnd = f.cum[(int)rs.sEnd];
    for (auto& ev : f.nodes) ev.s = f.cum[(int)ev.s];
    f.s = w;
    f.plan = runwayName() + (pick->back ? " > BACKTRACK > " : " > ") + routeNames(f.route) + " > STAND " + st.name;
    f.gHold = -1;
    f.gSince = 0;
    f.restRoute.clear();
    f.restNodes.clear();
    if (hold >= 0) {
        // Only the way to the holding point is reserved; the rest when the stand is free. The taxi
        // path it waits on is its own meanwhile, so nobody is sent in behind it.
        f.sFinal = f.sStop;
        f.sStop = f.nodes[hold + 1].s - (L * 0.5f + 26.0f);
        f.restRoute.assign(f.route.begin() + hold + 1, f.route.end());
        f.restNodes.assign(f.nodes.begin() + hold + 1, f.nodes.end());
        f.route.resize(hold + 1);
        f.nodes.resize(hold + 1);
        f.gHold = hold;
        f.exclEdge = f.route[hold].edge;
        f.plan += "  (HOLDS SHORT ON " + edges[f.route[hold].edge].name + " UNTIL THE STAND IS FREE)";
    }
    // appear on final
    f.x = kApproachDist;
    f.v = f.ac->vapp + 12;
    f.decided = false;
    f.pose = AircraftPose();
    f.pose.flaps = 0.6f;
    return true;
}

double Sim::etaThreshold(const Flight& f) const {
    return f.v > 1 ? std::max(0.0f, f.x) / f.v : 1e9;
}

void Sim::updHolding(Flight& f) {
    f.status = f.goArounds ? "IN THE CIRCUIT AFTER A GO-AROUND" : "IN THE HOLD, WAITING FOR APPROACH CLEARANCE";
    auto giveUp = [&]() {
        // an aircraft whose stand is about to come free (its holder has closed the doors) holds on
        // for up to ten minutes more rather than fly elsewhere
        double limit = opt[OT_DIVERT] * 60.0;
        if (const Flight* hd = f.stand >= 0 ? standHolder(f.stand, f.id) : nullptr)
            if (hd->doorsClosed || hd->ph == Phase::PushWait) limit += 600;
        // waiting only for traffic (departures on the taxi path or the runway) is not hopeless:
        // a quarter of an hour more
        if (f.wait.rfind("TAXI ROUTE", 0) == 0 || f.wait.rfind("RUNWAY IS NEEDED", 0) == 0 || f.wait.rfind("GAP FOR", 0) == 0) limit += 900;
        if (now - f.holdFrom > limit) {
            f.ph = Phase::Cancelled;
            f.status = "DIVERTED TO ANOTHER AIRPORT";
            f.tPhase = now;
            diverted++;
            book(L_PEN_DIVERT, 1500);
            today().skyHoldMin += (now - f.holdFrom) / 60.0;
            today().skyHolds++;
            releaseAll(f);
        }
    };
    if (now < f.notBefore) { setWait(f, "FLYING THE CIRCUIT BACK TO FINAL"); return; }
    if (activeRwy < 0) { setWait(f, "NO RUNWAY IS CONNECTED TO THE STANDS BY TAXI PATHS"); giveUp(); return; }
    // The stand. The planned one is kept unless it is still occupied. Then, in this order:
    //   another free stand that is no worse for the airline,
    //   land and wait on the ground when the stand will be free soon (and there is room to wait),
    //   any other free stand, even a worse one (the airline is compensated),
    //   stay in the hold.
    const Flight* holder = f.stand >= 0 ? standHolder(f.stand, f.id) : nullptr;
    bool waitOnGround = false;
    if (f.stand < 0 || holder) {
        const Offer* o = f.offer >= 0 ? &offers[f.offer] : nullptr;
        int oi = standIndex(f.stand);
        int want = o ? o->want : SC_REMOTE, cur = oi >= 0 ? ap->stands[oi].cls() : want;
        int alt = pickStand(f, true);
        if (alt == f.stand) alt = -1;
        if (alt < 0 && f.stand < 0) {
            // No stand was planned and none is free for the whole stay: the stand that fits and will
            // be free first becomes its stand, if that is soon. It lands and waits for it on the ground.
            double bestT = 1e18;
            int bestId = -1;
            for (size_t i = 0; i < ap->stands.size(); i++) {
                const Stand& s = ap->stands[i];
                if (standNode[i] < 0 || !standFits(s, f.ac, o)) continue;
                const Flight* hd = standHolder(s.id, f.id);
                if (!hd || (hd->ph != Phase::Parked && hd->ph != Phase::PushWait)) continue;
                int cl = 0;
                for (auto& g : flights)
                    if (g.id != f.id && g.stand == s.id && g.ph >= Phase::Approach && g.ph <= Phase::PushWait) cl++;
                if (cl != 1) continue;
                double t = offEst(*hd) + 30.0 * (double)s.cls() * (o && s.cls() > o->want ? 1.0 : 0.0);
                if (t < bestT) { bestT = t; bestId = s.id; }
            }
            if (bestId >= 0 && bestT - (now + 400) <= opt[OT_GROUNDWAIT] * 60.0) {
                f.stand = bestId;
                holder = standHolder(bestId, f.id);
                oi = standIndex(bestId);
                cur = ap->stands[oi].cls();
                f.note = "NO STAND WAS FREE FOR ITS SLOT: TAKES " + ap->stands[oi].name + " AS SOON AS " + (holder ? holder->call : std::string("IT")) + " HAS LEFT";
            }
        }
        bool asGood = alt >= 0 && ap->stands[standIndex(alt)].cls() <= std::max(want, cur);
        int claims = 0;
        for (auto& g : flights)
            if (g.id != f.id && g.stand == f.stand && g.ph >= Phase::Approach && g.ph <= Phase::PushWait) claims++;
        bool soon = holder && claims == 1 && offEst(*holder) - (now + 400) <= opt[OT_GROUNDWAIT] * 60.0;
        bool noRoom = false;
        if (soon && !asGood && activeRwy >= 0) {
            std::string keep = f.wait;
            double ks = f.waitSince;
            planArrival(f, false, holder, &noRoom);
            f.wait = keep;
            f.waitSince = ks;
        }
        waitOnGround = soon && !asGood && !noRoom;
        if (alt < 0 && !waitOnGround && now - f.holdFrom > opt[OT_GROUNDWAIT] * 60.0) {
            // Long enough in the air: a stand that is empty now, although another flight is planned on
            // it later (the one whose next flight is furthest away, at least a quarter of an hour).
            // That flight will look for another stand in its turn.
            double bestT = now + 900;
            for (size_t i = 0; i < ap->stands.size(); i++) {
                const Stand& s = ap->stands[i];
                if (s.id == f.stand || standNode[i] < 0 || !standFits(s, f.ac, o) || standHolder(s.id, f.id)) continue;
                double next = 1e17;
                for (auto& g : flights)
                    if (g.id != f.id && g.stand == s.id && g.ph < Phase::Approach) next = std::min(next, g.sta);
                if (next > bestT) { bestT = next; alt = s.id; }
            }
        }
        if (alt >= 0 && !waitOnGround) {
            const Stand& ns = ap->stands[standIndex(alt)];
            bool down = oi >= 0 && ns.cls() > std::max(want, cur);
            f.note = oi >= 0 ? "STAND CHANGED " + ap->stands[oi].name + " > " + ns.name + (holder ? " (" + holder->call + " STILL ON IT)" : "") +
                                   (down ? std::string(" - A ") + standClassName(ns.cls()) + " STAND INSTEAD OF " + standClassName(std::max(want, cur)) : std::string())
                             : "STAND " + ns.name + " ASSIGNED";
            f.stand = alt;
            f.standChanges++;
            today().standChanges++;
            holder = nullptr;
        }
    }
    if (f.stand < 0) { setWait(f, "NO FREE STAND THAT FITS " + std::string(f.ac->id)); giveUp(); return; }
    if (holder && !waitOnGround) {
        setWait(f, "STAND " + ap->stands[standIndex(f.stand)].name + " STILL OCCUPIED BY " + holder->call + " - NO OTHER STAND FREE");
        giveUp();
        return;
    }
    double gap = now - rwyLastRelease[activeRwy];
    if (gap < 75) { setWait(f, "SPACING BEHIND THE PREVIOUS ARRIVAL"); return; }
    // it must find the runway empty when it gets there: everybody using it before must be gone by then
    double tDecide = now + (kApproachDist - 1050) / (f.ac->vapp + 8.0);
    double busyUntil = now;
    for (auto& g : flights) {
        if (g.id == f.id || g.rwy != activeRwy) continue;
        bool uses = g.ph == Phase::Approach || g.ph == Phase::Rollout || g.ph == Phase::LineUp || g.ph == Phase::Takeoff || rwyLock[activeRwy] == g.id;
        if (!uses) continue;
        busyUntil = std::max(busyUntil, g.tRwyFree);
        if (tDecide < g.tRwyFree + 15) { setWait(f, "RUNWAY IS NEEDED BY " + g.call + " UNTIL " + hhmm(g.tRwyFree + 59)); return; }
    }
    // departures waiting at the runway get their gap between two landings
    for (auto& g : flights) {
        if (g.ph != Phase::HoldShort || g.rwy != activeRwy || now - g.tPhase < 20) continue;
        busyUntil += (g.sLine - g.s) / (g.backtrack ? 9.0 : 5.0) + (g.backtrack ? 30 : 0) + 6 + g.ac->vapp * 1.05 / 2.0 + 14 + 36;
        if (tDecide < busyUntil + 15) { setWait(f, "GAP FOR DEPARTURE " + g.call + " AT THE RUNWAY"); return; }
    }
    if (!planArrival(f, true, waitOnGround ? holder : nullptr)) { giveUp(); return; }
    rwyLastRelease[activeRwy] = now + (f.backtrack ? 90 : 0);
    f.ph = Phase::Approach;
    f.wait.clear();
    if (now - f.holdFrom > 600) { today().skyHolds++; today().skyHoldMin += (now - f.holdFrom) / 60.0; }
    if (f.gHold >= 0) f.note = "LANDS ALTHOUGH STAND " + ap->stands[standIndex(f.stand)].name + " IS STILL OCCUPIED BY " + holder->call + ": WAITS ON THE GROUND";
}

void Sim::updApproach(Flight& f, float h) {
    Vec2 T, d;
    float Lr;
    runwayGeom(f.rwy, f.rwyDir, T, d, Lr);
    float aim = std::min(300.0f, 0.2f * Lr), fl = std::min(220.0f, 0.1f * Lr);
    f.v = towards(f.v, f.ac->vapp + (f.x > 4500 ? 12.0f : 0.0f), 0.7f * h);
    f.x -= f.v * h;
    float alt = f.x > 230 ? f.x * kGlide : f.x > -fl ? 12.0f * (f.x + fl) * (f.x + fl) / ((230 + fl) * (230 + fl)) : 0.0f;
    // crosswind: the nose points into the wind on final and is kicked straight in the flare
    float xw = dot(dirOfHeading(windDir), perp(d)) * windSpd;
    float crab = asinf(clampf(xw / std::max(30.0f, f.v), -0.3f, 0.3f));
    float k = clampf((alt - 2) / 10.0f, 0, 1);
    f.pose.pos = T + d * (aim - f.x);
    f.pose.alt = alt;
    f.pose.rot = atan2f(d.y, d.x) + crab * k;
    f.pose.roll = (1 - k) * clampf(-xw * 0.5f, -4, 4);
    f.pose.pitch = f.x > 230 ? 2.5f : towards(f.pose.pitch, 5.5f, 2.0f * h);
    f.pose.flaps = towards(f.pose.flaps, 1, 0.08f * h);
    f.pose.gear = true;
    f.pose.spoilers = f.pose.reversers = 0;
    char b[96];
    snprintf(b, sizeof b, "ON FINAL %s  %.1f KM  %d M  %d KT", runwayName().c_str(), std::max(0.0f, f.x) / 1000, (int)alt, (int)(f.v * 1.944f));
    f.status = b;
    if (!f.decided && alt <= 55) {
        // the decision: the runway must be free, otherwise full power and round again
        f.decided = true;
        int holder = rwyLock[f.rwy];
        const Flight* g = holder >= 0 && holder != f.id ? flightById(holder) : nullptr;
        if (g) {
            f.ph = Phase::GoAround;
            f.tPhase = now;
            f.goArounds++;
            goArounds++;
            f.note = "WENT AROUND: RUNWAY OCCUPIED BY " + g->call;
            releaseAll(f);
            return;
        }
        rwyLock[f.rwy] = f.id;
    }
    if (f.x <= -fl) {
        f.ph = Phase::Rollout;
        f.pose.alt = 0;
        f.pose.roll = 0;
        f.v *= 0.95f;
        f.s = 0.25f * f.ac->L;
        if (rwyLock[f.rwy] < 0) rwyLock[f.rwy] = f.id;
        placeOnPath(f);
    }
}

void Sim::updGoAround(Flight& f, float h) {
    Vec2 T, d;
    float Lr;
    runwayGeom(f.rwy, f.rwyDir, T, d, Lr);
    float aim = std::min(300.0f, 0.2f * Lr);
    f.v = towards(f.v, f.ac->vapp + 22, 1.8f * h);
    f.x -= f.v * h;
    f.pose.pitch = towards(f.pose.pitch, 11, 3.0f * h);
    f.pose.alt += f.v * 0.11f * h * clampf((float)(now - f.tPhase) / 3.0f, 0, 1);
    f.pose.pos = T + d * (aim - f.x);
    f.pose.gear = now - f.tPhase < 6;
    f.pose.flaps = towards(f.pose.flaps, 0.4f, 0.1f * h);
    f.pose.roll = 0;
    f.status = "GOING AROUND - CLIMBING AWAY";
    if (f.x < -(Lr + 7000)) {
        f.ph = Phase::Holding;
        f.notBefore = now + 200;
        f.holdFrom = now;
    }
}

// ---------------------------------------------------------------- departure

// Chooses where to enter the runway, how the tug pushes the aircraft back, and reserves the route.
// The way an aircraft will leave its stand: the route to the runway and the taxi path its tail is
// pushed into. Nothing is reserved.
bool Sim::departPlan(const Flight& f, DepPlan& dp) const {
    int si = standIndex(f.stand);
    if (si < 0 || standNode[si] < 0 || activeRwy < 0) return false;
    const Stand& st = ap->stands[si];
    int ri = activeRwy, sn = standNode[si];
    Vec2 T, d;
    float Lr;
    runwayGeom(ri, activeDir, T, d, Lr);
    float L = f.ac->L;
    std::vector<RouteStep>& best = dp.best;
    float& bestCost = dp.cost;
    int& entry = dp.entry;
    bool& bt = dp.bt;
    best.clear();
    bestCost = 1e18f;
    entry = -1;
    bt = false;
    for (size_t n = 0; n < nodes.size(); n++) {
        if (nodes[n].rwy != ri) continue;
        bool exit = false;
        for (int e : nodes[n].edges) if (edges[e].rwy < 0) exit = true;
        if (!exit) continue;
        std::vector<RouteStep> r;
        float rl = 0;
        if (!findRoute(sn, (int)n, r, &rl, -1, taxiWidthNeed(f.ac->code)) || r.empty()) continue;
        if (edges[r.back().edge].rwy >= 0) continue;   // arrive at the runway from a taxi path, not along it
        float c = dot(nodes[n].p - T, d);
        bool back = Lr - c < (f.rwyNeed > 0 ? f.rwyNeed : f.ac->rwy) && c > 170;
        float cost = rl + (back ? c * 1.3f + 200 : 0.0f);
        if (cost < bestCost) { bestCost = cost; best = r; entry = (int)n; bt = back; }
    }
    if (entry < 0) return false;

    // the push: back along the route to the first junction with a spare taxi path, tail into that path
    int& nk = dp.nk;
    int& altEdge = dp.altEdge;
    int& kStep = dp.kStep;
    nk = -1;
    altEdge = -1;
    kStep = 0;
    float pushed = st.length * 0.5f;
    int node = sn;
    for (size_t i = 0; i <= best.size() && pushed < 260; i++) {
        if (pushed >= 0.45f * L)
            for (int ei : nodes[node].edges) {
                const Edge& e = edges[ei];
                if (e.rwy >= 0 || e.len < 0.5f * L) continue;
                if (i > 0 && best[i - 1].edge == ei) continue;
                if (i < best.size() && best[i].edge == ei) continue;
                int other = e.a == node ? e.b : e.a;
                if (nodes[other].stand >= 0) continue;
                altEdge = ei;
                break;
            }
        if (altEdge >= 0) { nk = node; kStep = (int)i; break; }
        if (i == best.size()) break;
        const Edge& e = edges[best[i].edge];
        if (e.rwy >= 0) break;
        pushed += e.len;
        node = best[i].fwd ? e.b : e.a;
    }
    return true;
}

// Where an arrival may wait on the ground for a stand that is still occupied: the last taxi path
// of its route that the aircraft leaving that stand will not need, that nobody else is routed over,
// and that is long enough to stand on clear of the runway and of the junctions. -1 = nowhere.
int Sim::holdStep(const Flight& f, const std::vector<RouteStep>& r, const Flight& holder) const {
    DepPlan dp;
    if (activeRwy < 0 || !departPlan(holder, dp)) return -1;
    // nor may it stand where any other parked aircraft has to pass to leave: they would wait for
    // each other for ever
    std::vector<int> outEdges;
    for (auto& g : flights) {
        if (g.id == f.id || g.id == holder.id || (g.ph != Phase::Parked && g.ph != Phase::PushWait)) continue;
        DepPlan gp;
        if (!departPlan(g, gp)) continue;
        for (auto& ds : gp.best) outEdges.push_back(ds.edge);
        if (gp.altEdge >= 0) outEdges.push_back(gp.altEdge);
    }
    float L = f.ac->L;
    for (int h = (int)r.size() - 2; h >= 0; h--) {
        const Edge& e = edges[r[h].edge];
        if (e.rwy >= 0) break;
        int endNode = r[h].fwd ? e.b : e.a;
        bool bad = nodes[endNode].rwy >= 0 || nodes[endNode].stand >= 0;
        if (e.len < L + 26.0f + (h == 0 ? ap->runways[activeRwy].width * 0.5f + 35.0f : 22.0f)) bad = true;
        if (r[h].edge == dp.altEdge) bad = true;
        for (auto& ds : dp.best) if (ds.edge == r[h].edge) bad = true;
        for (int oe : outEdges) if (oe == r[h].edge) bad = true;
        for (auto& g : flights) {
            if (bad) break;
            if (g.id == f.id) continue;
            if (g.exclEdge == r[h].edge) bad = true;
            for (size_t k = (size_t)std::max(0, g.routeIdx); k < g.route.size(); k++) if (g.route[k].edge == r[h].edge) bad = true;
            for (auto& rs : g.restRoute) if (rs.edge == r[h].edge) bad = true;
        }
        if (!bad) return h;
    }
    return -1;
}

// The aircraft holds short on the ground until its stand is free; if that takes longer than the
// COO allows, it is sent to another free stand.
void Sim::groundHold(Flight& f, bool tick) {
    int si = standIndex(f.stand);
    if (si < 0) return;
    const std::string& sname = ap->stands[si].name;
    const Flight* holder = standHolder(f.stand, f.id);
    bool at = f.s >= f.sStop - 0.8f && f.v < 0.3f;
    auto endWait = [&]() {
        if (f.gSince > 0) { f.gWaited += (float)(now - f.gSince); today().groundWaitMin += (now - f.gSince) / 60.0; }
        f.gSince = 0;
    };
    if (!holder) {
        int g = routeConflict(f.restRoute, f.id, -1);
        if (g < 0) {   // the stand is free and so is the way to it
            f.route.insert(f.route.end(), f.restRoute.begin(), f.restRoute.end());
            f.nodes.insert(f.nodes.end(), f.restNodes.begin(), f.restNodes.end());
            f.restRoute.clear();
            f.restNodes.clear();
            f.sStop = f.sFinal;
            f.gHold = -1;
            f.exclEdge = -1;
            endWait();
            f.wait.clear();
            return;
        }
        const Flight* o = flightById(g);
        if (at) setWait(f, "STAND " + sname + " IS FREE, THE TAXI PATH TO IT IS STILL USED BY " + (o ? o->call : std::string("TRAFFIC")));
    } else if (at) setWait(f, "ON THE GROUND, WAITING FOR STAND " + sname + ": " + holder->call + " IS STILL ON IT");
    if (!at) return;
    if (f.gSince == 0) { f.gSince = now; today().groundWaits++; }
    if (!holder || !tick || now - f.gSince < opt[OT_GROUNDWAIT] * 60.0) return;
    // waited long enough: any other free stand it can reach from here
    std::vector<int> ch;
    standChoices(f, true, ch);
    const Offer* o = f.offer >= 0 ? &offers[f.offer] : nullptr;
    for (int id : ch) {
        if (id == f.stand) continue;
        int old = f.stand;
        if (!replanFromHold(f, id)) continue;
        const Stand& ns = ap->stands[standIndex(id)];
        int oi = standIndex(old);
        char b[200];
        snprintf(b, sizeof b, "WAITED %d MIN ON THE GROUND FOR STAND %s (%s STILL ON IT): SENT TO %s%s%s", (int)((now - f.gSince) / 60),
                 oi >= 0 ? ap->stands[oi].name.c_str() : "?", holder->call.c_str(), ns.name.c_str(),
                 o && ns.cls() > o->want ? ", A " : "", o && ns.cls() > o->want ? (std::string(standClassName(ns.cls())) + " STAND").c_str() : "");
        f.note = b;
        f.standChanges++;
        today().standChanges++;
        endWait();
        f.wait.clear();
        return;
    }
}

// From the holding point to another stand: the taxi path it stands on, then the shortest way on.
bool Sim::replanFromHold(Flight& f, int standId) {
    int si = standIndex(standId);
    if (si < 0 || standNode[si] < 0 || f.restNodes.empty() || f.route.empty()) return false;
    int ahead = f.restNodes[0].node;
    RouteStep cur = f.route.back();
    std::vector<RouteStep> r;
    if (!findRoute(ahead, standNode[si], r, nullptr, cur.edge, taxiWidthNeed(f.ac->code))) return false;
    if (routeConflict(r, f.id, -1) >= 0) return false;
    const Stand& st = ap->stands[si];
    float L = f.ac->L, w = 0.25f * L;
    Vec2 nose = {cosf(f.pose.rot), sinf(f.pose.rot)}, p0 = f.pose.pos;
    f.path.clear();
    std::vector<float> sv;
    auto add = [&](Vec2 p, float v) {
        if (!f.path.empty() && dist(f.path.back(), p) < 0.3f) return;
        if (!f.path.empty()) sv.push_back(v);
        f.path.push_back(p);
    };
    float taxiV = f.ac->code >= 'D' ? 10.0f : 12.0f;
    add(p0 - nose * w, 6);
    add(p0, 6);
    add(nodes[ahead].p, 7);
    f.nodes.clear();
    f.route.clear();
    f.nodes.push_back({ahead, (float)(f.path.size() - 1)});
    cur.sEnd = (float)(f.path.size() - 1);
    f.route.push_back(cur);
    for (auto rs : r) {
        const Edge& e = edges[rs.edge];
        int nxt = rs.fwd ? e.b : e.a;
        float v = e.rwy >= 0 ? 15.0f : (nodes[nxt].stand >= 0 || e.width < 16) ? 7.0f : taxiV;
        if (rs.fwd) for (size_t k = 1; k < e.pts.size(); k++) add(e.pts[k], v);
        else for (int k = (int)e.pts.size() - 2; k >= 0; k--) add(e.pts[k], v);
        rs.sEnd = (float)(f.path.size() - 1);
        f.route.push_back(rs);
        f.nodes.push_back({nxt, (float)(f.path.size() - 1)});
    }
    add(st.parkPos(L), 4);
    add(st.parkPos(L) + st.nose() * w, 4);
    finishPath(f, w);
    for (size_t i = 0; i < sv.size() && i < f.segV.size(); i++) f.segV[i] = sv[i];
    for (auto& rs : f.route) rs.sEnd = f.cum[(int)rs.sEnd];
    for (auto& ev : f.nodes) ev.s = f.cum[(int)ev.s];
    for (size_t n = 0; n < nodes.size(); n++) {
        if (nodes[n].owner != f.id) continue;
        bool keep = false;
        for (auto& ev : f.nodes) if (ev.node == (int)n) keep = true;
        if (!keep) nodes[n].owner = -1;
    }
    f.routeIdx = 0;
    f.s = w;
    f.v = 0;
    f.gHold = -1;
    f.exclEdge = -1;
    f.restRoute.clear();
    f.restNodes.clear();
    f.stand = standId;
    f.plan = "FROM THE HOLDING POINT > " + routeNames(r) + " > STAND " + st.name;
    (void)L;
    return true;
}

// Chooses where to enter the runway, how the tug pushes the aircraft back, and reserves the route.
bool Sim::planDeparture(Flight& f, bool commit) {
    int si = standIndex(f.stand);
    if (si < 0 || standNode[si] < 0) { setWait(f, "STAND HAS NO TAXI PATH"); return false; }
    if (activeRwy < 0) { setWait(f, "NO RUNWAY AVAILABLE"); return false; }
    const Stand& st = ap->stands[si];
    int ri = activeRwy, sn = standNode[si];
    Vec2 T, d;
    float Lr;
    runwayGeom(ri, activeDir, T, d, Lr);
    float L = f.ac->L, w = 0.25f * L;
    DepPlan dp;
    if (!departPlan(f, dp)) { setWait(f, "NO TAXI ROUTE FROM STAND " + st.name + " TO THE RUNWAY"); return false; }
    std::vector<RouteStep>& best = dp.best;
    float bestCost = dp.cost;
    int entry = dp.entry, nk = dp.nk, altEdge = dp.altEdge, kStep = dp.kStep;
    bool bt = dp.bt;
    int g = routeConflict(best, f.id, altEdge);
    if (g >= 0) {
        const Flight* o = flightById(g);
        setWait(f, "PUSHBACK: TAXI ROUTE IN USE THE OTHER WAY BY " + (o ? o->call : std::string("TRAFFIC")));
        return false;
    }
    if (!commit) return true;

    f.rwy = ri;
    f.rwyDir = activeDir;
    f.entryNode = entry;
    f.backtrack = bt;
    f.route = best;
    for (auto& rs : f.route) rs.sEnd = 1e9f;
    f.routeIdx = 0;
    f.exclEdge = altEdge;
    f.tailEdge = altEdge;
    f.tailNode = nk;
    f.nodes.clear();
    f.resume.clear();
    f.reverse = true;
    f.needSwing = altEdge < 0;
    f.swing = 0;
    f.path.clear();
    auto add = [&](Vec2 p) { if (f.path.empty() || dist(f.path.back(), p) > 0.3f) f.path.push_back(p); };
    add(st.parkPos(L) + st.nose() * w);
    add(st.parkPos(L));
    add(nodes[sn].p);
    f.nodes.push_back({sn, (float)(f.path.size() - 1)});
    auto edgePts = [&](const RouteStep& rs) {
        std::vector<Vec2> p = edges[rs.edge].pts;
        if (!rs.fwd) std::reverse(p.begin(), p.end());
        return p;
    };
    if (altEdge >= 0) {
        for (int i = 0; i < kStep; i++) {
            std::vector<Vec2> p = edgePts(f.route[i]);
            for (size_t k = 1; k < p.size(); k++) add(p[k]);
            f.route[i].sEnd = (float)(f.path.size() - 1);
            const Edge& e = edges[f.route[i].edge];
            f.nodes.push_back({f.route[i].fwd ? e.b : e.a, (float)(f.path.size() - 1)});
        }
        // into the spare path, tail first
        const Edge& e = edges[altEdge];
        std::vector<Vec2> p = e.pts;
        if (e.a != nk) std::reverse(p.begin(), p.end());
        float want = std::min(e.len - 2, 0.6f * L + 12), run = 0;
        std::vector<Vec2> tail = {p[0]};
        for (size_t k = 1; k < p.size(); k++) {
            float sl = dist(p[k - 1], p[k]);
            if (run + sl >= want) { tail.push_back(lerp(p[k - 1], p[k], (want - run) / std::max(0.01f, sl))); run = want; break; }
            tail.push_back(p[k]);
            run += sl;
        }
        for (size_t k = 1; k < tail.size(); k++) add(tail[k]);
        size_t stopIdx = f.path.size() - 1;
        Vec2 dirT = normalize(tail.back() - tail[tail.size() - 2]);
        add(tail.back() + dirT * w);
        f.resume.assign(tail.rbegin() + 1, tail.rend());   // back to the junction
        f.resumeStep = kStep;
        f.resumeNode = nk;
        finishPath(f, w);
        f.sStop = f.cum[stopIdx];
    } else {
        // no spare path near: push straight back along the route, then the tug swings the aircraft round
        float want = std::min(L + 15, std::max(5.0f, bestCost - 10)), run = 0;
        bool cut = false;
        size_t stopIdx = f.path.size() - 1;
        for (size_t i = 0; i < f.route.size() && !cut; i++) {
            std::vector<Vec2> p = edgePts(f.route[i]);
            const Edge& e = edges[f.route[i].edge];
            for (size_t k = 1; k < p.size(); k++) {
                float sl = dist(p[k - 1], p[k]);
                if (run + sl >= want) {
                    add(lerp(p[k - 1], p[k], (want - run) / std::max(0.01f, sl)));
                    stopIdx = f.path.size() - 1;
                    add(f.path.back() + normalize(p[k] - p[k - 1]) * w);
                    for (size_t m = k; m < p.size(); m++) f.resume.push_back(p[m]);
                    f.resumeStep = (int)i + 1;
                    f.resumeNode = f.route[i].fwd ? e.b : e.a;
                    cut = true;
                    break;
                }
                add(p[k]);
                run += sl;
            }
            if (!cut) {
                f.route[i].sEnd = (float)(f.path.size() - 1);
                f.nodes.push_back({f.route[i].fwd ? e.b : e.a, (float)(f.path.size() - 1)});
            }
        }
        if (!cut) {   // the whole route is shorter than the push: stop at its end
            stopIdx = f.path.size() - 1;
            Vec2 a = f.path[f.path.size() - 2], b = f.path.back();
            add(b + normalize(b - a) * w);
            f.resumeStep = (int)f.route.size();
            f.resumeNode = entry;
        }
        finishPath(f, w);
        f.sStop = f.cum[stopIdx];
    }
    for (auto& rs : f.route) if (rs.sEnd < 1e8f) rs.sEnd = f.cum[(int)rs.sEnd];
    for (auto& ev : f.nodes) ev.s = f.cum[(int)ev.s];
    for (auto& v : f.segV) v = 2;
    f.s = w;
    f.v = 0;
    f.plan = "PUSHBACK > " + routeNames(f.route) + " > " + runwayName() + (bt ? " (BACKTRACK)" : "");
    return true;
}

// After the push: the forward path to the holding point and on to the line-up position.
void Sim::buildTaxiOut(Flight& f) {
    Vec2 T, d;
    float Lr;
    runwayGeom(f.rwy, f.rwyDir, T, d, Lr);
    const Runway& rw = ap->runways[f.rwy];
    float L = f.ac->L, w = 0.25f * L;
    Vec2 nose = {cosf(f.pose.rot), sinf(f.pose.rot)};
    Vec2 p0 = f.pose.pos;
    f.path.clear();
    std::vector<float> sv;
    auto add = [&](Vec2 p, float v) {
        if (!f.path.empty() && dist(f.path.back(), p) < 0.3f) return;
        if (!f.path.empty()) sv.push_back(v);
        f.path.push_back(p);
    };
    std::vector<NodeEvent> ev;
    float taxiV = f.ac->code >= 'D' ? 10.0f : 12.0f;
    add(p0 - nose * w, 6);
    add(p0, 6);
    for (auto& p : f.resume) add(p, 6);
    size_t exclIdx = f.path.size() - 1;
    if (f.resumeNode >= 0) ev.push_back({f.resumeNode, (float)(f.path.size() - 1)});
    for (int i = 0; i < f.resumeStep && i < (int)f.route.size(); i++) f.route[i].sEnd = -1e9f;
    for (int i = f.resumeStep; i < (int)f.route.size(); i++) {
        RouteStep& rs = f.route[i];
        const Edge& e = edges[rs.edge];
        int nxt = rs.fwd ? e.b : e.a;
        float v = e.rwy >= 0 ? 15.0f : e.width < 16 ? 7.0f : taxiV;
        if (rs.fwd) for (size_t k = 1; k < e.pts.size(); k++) add(e.pts[k], v);
        else for (int k = (int)e.pts.size() - 2; k >= 0; k--) add(e.pts[k], v);
        rs.sEnd = (float)(f.path.size() - 1);
        ev.push_back({nxt, (float)(f.path.size() - 1)});
    }
    size_t entryIdx = f.path.size() - 1;
    Vec2 E = nodes[f.entryNode].p;
    float c = dot(E - T, d);
    size_t lineIdx;
    if (f.backtrack && c > 170) {
        std::vector<Vec2> u;
        uturn(u, T + d * (L * 0.5f + 14 + rw.width * 0.2f), d * -1.0f, rw.width);
        for (auto& p : u) add(p, 12);
        lineIdx = f.path.size() - 1;
        add(f.path.back() + d * w, 12);
    } else {
        add(E + d * 45.0f, 8);
        lineIdx = f.path.size() - 1;
        add(E + d * (45.0f + w), 8);
    }
    finishPath(f, w);
    for (size_t i = 0; i < sv.size() && i < f.segV.size(); i++) f.segV[i] = sv[i];
    for (int i = f.resumeStep; i < (int)f.route.size(); i++) f.route[i].sEnd = f.cum[(int)f.route[i].sEnd];
    for (auto& e2 : ev) e2.s = f.cum[(int)e2.s];
    // junctions it still holds from the push stay locked; the others are given back
    for (size_t n = 0; n < nodes.size(); n++) {
        if (nodes[n].owner != f.id) continue;
        bool keep = false;
        for (auto& e2 : ev) if (e2.node == (int)n) keep = true;
        if (!keep) nodes[n].owner = -1;
    }
    f.nodes = ev;
    f.routeIdx = std::min(f.resumeStep, (int)f.route.size());
    f.sExcl = f.cum[exclIdx] + L * 0.5f;
    f.reverse = false;
    f.s = w;
    f.v = 0;
    f.sLine = f.cum[lineIdx];
    f.sHold = std::max(f.s, f.cum[entryIdx] - (rw.width * 0.5f + 45));
    f.sStop = f.sHold;
    placeOnPath(f);
}

void Sim::updGround(Flight& f, float h) {
    const AircraftInfo* ac = f.ac;
    float L = ac->L;
    float taxiV = ac->code >= 'D' ? 10.0f : 12.0f;
    int si = standIndex(f.stand);
    const Stand* st = si >= 0 ? &ap->stands[si] : nullptr;
    switch (f.ph) {
        case Phase::Rollout: {
            float cap = std::max(14.0f, f.v - f.rollDecel * h);
            follow(f, h, cap, std::max(2.6f, f.rollDecel));
            f.pose.pitch = towards(f.pose.pitch, 0, 2.5f * h);
            f.pose.spoilers = towards(f.pose.spoilers, 1, 2.0f * h);
            f.pose.reversers = towards(f.pose.reversers, f.v > 32 ? 1.0f : 0.0f, 0.8f * h);
            f.status = f.pose.reversers > 0.5f ? "LANDED - REVERSE THRUST AND BRAKES" : "LANDED - BRAKING";
            if (f.v <= 15.5f) f.ph = Phase::TaxiIn;
            break;
        }
        case Phase::TaxiIn: {
            if (f.gHold >= 0) groundHold(f, (int)now != (int)(now - h));
            follow(f, h, 15.0f, 1.1f);
            f.pose.spoilers = towards(f.pose.spoilers, 0, 1.0f * h);
            f.pose.reversers = towards(f.pose.reversers, 0, 0.8f * h);
            f.pose.flaps = towards(f.pose.flaps, 0, 0.06f * h);
            f.pose.pitch = 0;
            if (f.rwy >= 0 && rwyLock[f.rwy] == f.id) {
                const Runway& r = ap->runways[f.rwy];
                if (distPointSeg(f.pose.pos, r.a, r.b) > r.width * 0.5f + 30) rwyLock[f.rwy] = -1;
                else f.status = f.backtrack ? "BACKTRACKING ON THE RUNWAY TO THE EXIT" : "VACATING THE RUNWAY";
            } else if (st) f.status = f.gHold >= 0 && f.v < 0.3f && f.gSince > 0 ? "HOLDING ON THE TAXIWAY: STAND " + st->name + " IS NOT FREE YET" : "TAXI TO STAND " + st->name;
            if (f.gHold < 0 && f.s >= f.sStop - 0.4f && f.v < 0.3f && st) {
                f.ph = Phase::Parked;
                f.tPark = now;
                f.pose.pos = st->parkPos(L);
                f.pose.rot = st->rot;
                f.pose.flaps = f.pose.spoilers = f.pose.reversers = 0;
                f.v = 0;
                if (f.rwy >= 0 && rwyLock[f.rwy] == f.id) rwyLock[f.rwy] = -1;
                releaseAll(f);
                f.wait.clear();
                f.plan.clear();
            }
            break;
        }
        case Phase::Pushback: {
            if (f.s < f.sStop - 0.3f) {
                follow(f, h, 1.8f, 0.8f);
                f.status = "PUSHBACK BY TUG";
            } else if (f.needSwing && f.swing < kPi) {
                if (f.swing == 0) f.swingFrom = f.pose.rot;
                f.swing = std::min(kPi, f.swing + rad(7.0f) * h);
                f.pose.rot = f.swingFrom + f.swing;
                f.status = "TUG TURNS THE AIRCRAFT TOWARDS THE RUNWAY";
            } else {
                f.ph = Phase::StartUp;
                f.tPhase = now + 60;
                f.v = 0;
                f.ramp = false;
                if (f.vTug >= 0) { vehicles[f.vTug].attached = false; releaseVeh(f.vTug); }
            }
            if (f.vTug >= 0) {
                SimVehicle& tug = vehicles[f.vTug];
                Vec2 nose = {cosf(f.pose.rot), sinf(f.pose.rot)};
                tug.pos = f.pose.pos + nose * (L * 0.5f + 3.4f);
                tug.rot = f.pose.rot + kPi;
                tug.attached = true;
                tug.exitPath.clear();
            }
            break;
        }
        case Phase::StartUp:
            f.status = "ENGINE START";
            setWait(f, "ENGINES STARTING, TUG DISCONNECTING");
            if (now >= f.tPhase) {
                buildTaxiOut(f);
                f.ph = Phase::TaxiOut;
                f.wait.clear();
            }
            break;
        case Phase::TaxiOut: {
            f.sStop = f.sHold;
            follow(f, h, taxiV, 1.1f);
            f.pose.flaps = towards(f.pose.flaps, 0.4f, 0.05f * h);
            if (f.exclEdge >= 0 && f.s > f.sExcl) f.exclEdge = -1;
            f.status = "TAXI TO " + runwayName();
            if (f.s >= f.sHold - 0.5f && f.v < 0.1f) { f.ph = Phase::HoldShort; f.tPhase = now; }
            break;
        }
        case Phase::HoldShort: {
            f.status = "HOLDING SHORT OF THE RUNWAY";
            f.pose.flaps = towards(f.pose.flaps, 0.4f, 0.05f * h);
            int holder = rwyLock[f.rwy];
            const Flight* g = holder >= 0 && holder != f.id ? flightById(holder) : nullptr;
            if (holder >= 0 && holder != f.id && !g) { rwyLock[f.rwy] = -1; holder = -1; }
            if (g) { setWait(f, "RUNWAY OCCUPIED BY " + g->call); break; }
            // enough time to line up and go before the next landing?
            double occ = (f.sLine - f.s) / (f.backtrack ? 9.0 : 5.0) + (f.backtrack ? 30 : 0) + 6 + f.ac->vapp * 1.05 / 2.0 + 14;
            double need = occ + 36;
            const Flight* lander = nullptr;
            for (auto& o : flights)
                if (o.ph == Phase::Approach && o.rwy == f.rwy && etaThreshold(o) < need) { lander = &o; break; }
            if (lander) { setWait(f, "LANDING TRAFFIC ON FINAL: " + lander->call); break; }
            rwyLock[f.rwy] = f.id;
            f.tRwyFree = now + occ;
            f.sStop = f.sLine;
            f.decided = false;
            f.ph = Phase::LineUp;
            f.wait.clear();
            break;
        }
        case Phase::LineUp: {
            follow(f, h, f.backtrack ? 12.0f : 8.0f, 1.1f);
            f.status = f.backtrack ? "BACKTRACKING TO THE START OF THE RUNWAY" : "LINING UP";
            if (f.s >= f.sLine - 0.4f && f.v < 0.2f) {
                if (!f.decided) { f.decided = true; f.tReady = now + 4; }
                else if (now >= f.tReady) {
                    f.ph = Phase::Takeoff;
                    f.tPhase = now;
                    Vec2 T, d;
                    float Lr;
                    runwayGeom(f.rwy, f.rwyDir, T, d, Lr);
                    f.pose.rot = atan2f(d.y, d.x);
                    int keep = f.rwy;
                    releaseAll(f);
                    f.rwy = keep;
                }
            }
            break;
        }
        default: break;
    }
}

void Sim::updTakeoff(Flight& f, float h) {
    Vec2 T, d;
    float Lr;
    runwayGeom(f.rwy, f.rwyDir, T, d, Lr);
    float vr = f.ac->vapp * 1.05f;
    float along = dot(f.pose.pos - T, d);
    if (f.ph == Phase::Takeoff) {
        float a = clampf(vr * vr / (2 * std::max(300.0f, 0.6f * (Lr - along))), 1.9f, 3.6f);
        f.v += a * h;
        f.pose.pos += d * (f.v * h);
        f.pose.flaps = 0.4f;
        f.status = "TAKE-OFF ROLL";
        if (f.v >= vr) {
            f.pose.pitch = towards(f.pose.pitch, 13, 3.5f * h);
            f.status = "ROTATE";
            if (f.pose.pitch >= 7) { f.ph = Phase::Climb; f.tPhase = now; }
        }
        return;
    }
    f.v = towards(f.v, vr + 30, 1.0f * h);
    float xw = dot(dirOfHeading(windDir), perp(d)) * windSpd;
    float crab = asinf(clampf(xw / std::max(30.0f, f.v), -0.3f, 0.3f)) * clampf(f.pose.alt / 40.0f, 0, 1);
    f.pose.pos += d * (f.v * h);
    f.pose.alt += f.v * 0.13f * h * clampf((float)(now - f.tPhase) / 2.5f, 0.15f, 1);
    f.pose.pitch = towards(f.pose.pitch, 11, 1.5f * h);
    f.pose.rot = atan2f(d.y, d.x) + crab;
    f.pose.gear = f.pose.alt < 20;
    if (f.pose.alt > 150) f.pose.flaps = towards(f.pose.flaps, 0, 0.05f * h);
    f.status = "CLIMBING OUT";
    if (f.rwy >= 0 && rwyLock[f.rwy] == f.id && f.pose.alt > 45) rwyLock[f.rwy] = -1;
    if (along > Lr + 9000) {
        if (f.rwy >= 0 && rwyLock[f.rwy] == f.id) rwyLock[f.rwy] = -1;
        f.ph = Phase::Done;
        f.tPhase = now;
    }
}

// ---------------------------------------------------------------- the clock

void Sim::update(float realDt) {
    if (!ap || paused) return;
    double simDt = std::min(realDt, 0.1f) * speed();
    int n = std::max(1, std::min(400, (int)std::ceil(simDt / 0.2)));
    float h = (float)(simDt / n);
    // the passengers move once a frame, or once a simulated second when time runs fast
    double paxStep = std::min(1.0, simDt) - 1e-6;
    for (int i = 0; i < n; i++) {
        step(h);
        paxAcc += h;
        if (paxAcc >= paxStep || i == n - 1) { paxUpdate((float)paxAcc); paxAcc = 0; }
    }
}

void Sim::step(float h) {
    now += h;
    if (now - lastWind > 60) {
        lastWind = now;
        windDir = wrap360(windDir + (frand() - 0.5f) * 5);
        windSpd = clampf(windSpd + (frand() - 0.5f) * 0.5f, 0.5f, 11);
        chooseRunway();
    }
    int day = (int)(now / 86400);
    // a closed airport gets no aircraft; who is here already is still served
    if (opened && day != plannedDay) planDay(day, plannedDay < 0);
    if (opened && now - lastGA > 420) { lastGA = now; spawnGA(); }

    bool tick = (int)(now) != (int)(now - h);   // once a simulated second
    for (size_t i = 0; i < flights.size(); i++) {
        Flight& f = flights[i];
        switch (f.ph) {
            case Phase::Scheduled:
                f.status = "DUE " + hhmm(f.sta);
                if (now >= f.sta - 420) { f.ph = Phase::Holding; f.holdFrom = now; }
                break;
            case Phase::Holding: if (tick) updHolding(f); break;
            case Phase::Approach: updApproach(f, h); break;
            case Phase::GoAround: updGoAround(f, h); break;
            case Phase::Parked: updParked(f, h); break;
            case Phase::PushWait:
                f.status = "READY FOR PUSHBACK";
                if (tick) {
                    if (f.vTug < 0) { f.wantTug = true; f.vTug = acquire(V_TUG, f); }
                    if (f.vTug < 0) { setWait(f, lackOf(V_TUG)); today().vehWait[V_TUG] += 1.0 / 60; }
                    else if (vehicles[f.vTug].state != 2) setWait(f, "PUSHBACK TUG ON ITS WAY");
                    else if (!planDeparture(f, true)) { if (f.pushFrom <= 0) f.pushFrom = now; }
                    else {
                        f.pushFrom = 0;
                        f.ph = Phase::Pushback;
                        f.wait.clear();
                        if (!f.paid) {
                            f.paid = true;
                            settle(f);
                            handled++;
                        }
                    }
                }
                break;
            case Phase::Takeoff:
            case Phase::Climb: updTakeoff(f, h); break;
            case Phase::Done:
            case Phase::Cancelled: break;
            default: updGround(f, h); break;
        }
        // engines, propellers and lights
        bool running = (f.ph >= Phase::Approach && f.ph <= Phase::TaxiIn) || (f.ph >= Phase::StartUp && f.ph <= Phase::Climb) ||
                       (f.ph == Phase::Parked && now - f.tPark < 25);
        bool air = f.pose.alt > 1;
        if (running) f.pose.propAngle = fmodf(f.pose.propAngle + (air || f.ph == Phase::Takeoff ? 70.0f : 26.0f) * h, 2 * kPi);
        f.pose.lights = visible(f);
        f.pose.beacon = running || f.ph == Phase::Pushback;
        f.pose.strobe = air || f.ph == Phase::Rollout || f.ph == Phase::Takeoff || f.ph == Phase::LineUp;
        f.pose.landing = f.ph == Phase::Approach || f.ph == Phase::Rollout || f.ph == Phase::Takeoff || f.ph == Phase::Climb || f.ph == Phase::LineUp;
    }
    for (auto& v : vehicles) updVehicle(v, h);
    mgmtTick(h, tick);
    // forget flights that left a while ago
    if (tick) {
        for (size_t i = 0; i < streams.size(); i++)
            if (streams[i].flight >= 0 && !streams[i].done && !streams[i].open && streamEnd((int)i) < now) streams[i].done = true;
        for (auto& f : flights)
            if ((f.ph == Phase::Done || f.ph == Phase::Cancelled) && now - f.tPhase > 900) killStreams(f.id);
        flights.erase(std::remove_if(flights.begin(), flights.end(), [&](const Flight& f) {
            return (f.ph == Phase::Done || f.ph == Phase::Cancelled) && now - f.tPhase > 900;
        }), flights.end());
    }
}

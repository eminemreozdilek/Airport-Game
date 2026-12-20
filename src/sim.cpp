// sim.cpp - the taxi network, the runway rules and every phase of a flight.
// Turnaround services, vehicles, passengers and contracts are in sim_ground.cpp.
#include "sim.h"
#include "termnav.h"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <queue>

namespace {

const float kGlide = 0.0524f;        // 3 degree approach
const float kApproachDist = 9000;    // where an aircraft appears on final

float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
float towards(float cur, float tgt, float rate) { return cur + clampf(tgt - cur, -rate, rate); }

unsigned hmix(unsigned h, float v) {
    unsigned u;
    memcpy(&u, &v, 4);
    return h ^ (u + 0x9e3779b9u + (h << 6) + (h >> 2));
}

// What the operations are built from, in three parts (Sim::refresh rebuilds only what changed).
// The taxi network: runways, taxi paths, stands.
unsigned hashGraph(const Airport& a) {
    unsigned h = 17;
    for (auto& r : a.runways) { h = hmix(h, r.a.x); h = hmix(h, r.a.y); h = hmix(h, r.b.x); h = hmix(h, r.b.y); h = hmix(h, r.width); }
    for (auto& p : a.paths) { for (auto& q : p.pts) { h = hmix(h, q.x); h = hmix(h, q.y); } h = hmix(h, (float)p.dir); h = hmix(h, p.width); }
    for (auto& s : a.stands) {
        h = hmix(h, (float)s.id);
        h = hmix(h, s.pos.x); h = hmix(h, s.pos.y); h = hmix(h, s.rot); h = hmix(h, s.width); h = hmix(h, s.length);
        h = hmix(h, (float)s.use + 10 * (float)s.boarding);
    }
    return h;
}
// Where the vehicles live: the vehicle parks and fuel depots.
unsigned hashParks(const Airport& a) {
    unsigned h = 23;
    for (auto& v : a.vparks) { for (auto& q : v.pts) { h = hmix(h, q.x); h = hmix(h, q.y); } h = hmix(h, (float)v.kind); }
    return h;
}
// Where they drive: service roads, aprons, taxiways.
unsigned hashDrive(const Airport& a) {
    unsigned h = 29;
    for (auto& r : a.roads) { for (auto& q : r.pts) { h = hmix(h, q.x); h = hmix(h, q.y); } h = hmix(h, r.width); }
    for (auto* polys : {&a.aprons, &a.taxiways})
        for (auto& p : *polys) { for (auto& q : p.pts) { h = hmix(h, q.x); h = hmix(h, q.y); } h = hmix(h, 1e5f); }
    return h;
}
// The terminals (outline, floors, zones, walls, objects) and which gate each stand uses.
unsigned hashTerms(const Airport& a) {
    unsigned h = 41;
    for (auto& t : a.terminals) { h = hmix(h, (float)t.id); h = hmix(h, (float)(termHash(t) & 0xffffff)); }
    for (auto& s : a.stands) { h = hmix(h, (float)s.gateId); h = hmix(h, (float)s.gate2Id + 0.1f * (float)s.bridgeUse); }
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


Sim::Sim() {
    buildMarket();
    for (int i = 0; i < OT_COUNT; i++) opt[i] = optDef(i).def;
    for (int i = 0; i < SR_COUNT; i++) hired[i] = 0;
    for (int k = 0; k < V_KINDS; k++) fleet[k] = 0;
}

float Sim::speed() const {
    static const float k[kSpeeds] = {1, 2, 5, 15, 60, 120, 300, 600};
    return k[std::max(0, std::min(speedIdx, kSpeeds - 1))];
}
void Sim::faster() { speedIdx = std::min(kSpeeds - 1, speedIdx + 1); }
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

void Sim::signatures() {
    sigGraph = hashGraph(*ap);
    sigParks = hashParks(*ap);
    sigDrive = hashDrive(*ap);
    sigTerms = hashTerms(*ap);
}

void Sim::attach(const Airport* a, const std::string& savePath) {
    bool first = ap == nullptr;
    ap = a;
    if (!stateLoaded_) bindSave(savePath);
    unsigned g = sigGraph, p = sigParks, d = sigDrive, t = sigTerms;
    signatures();
    bool cg = g != sigGraph, cp = p != sigParks, cd = d != sigDrive, ct = t != sigTerms;
    if (first || fresh_) {
        fresh_ = false;
        reset();
    } else if (cg || cp || cd || ct) refresh(cg, cp, cd, ct);
    payBuild();   // what was built (or pulled down) since the last time is paid now
}

// The airport was edited while it runs. Only what depends on the change is built again; the
// aircraft, the vehicles and the passengers stay where they can:
//   taxi network changed (runways, taxi paths, stands): an aircraft on final or going around goes
//     back to the hold; one that has landed is towed to its stand (or another free one that fits);
//     one that is pushing back, taxiing out or taking off counts as departed; one on a stand stays
//     on it, at the stand's new place, or is towed to a free stand when its own is gone;
//   vehicle parks changed: the vehicles start again from their bays (a bus load of passengers is
//     set down where it was going); roads or aprons changed: they keep going and find new ways;
//   terminals changed: every passenger stays, at the nearest place to stand in the new layout.
void Sim::refresh(bool graph, bool parks, bool drv, bool terms) {
    // the vehicles: rebuilt when their bays changed, or (an airport without vehicle parks) when the
    // stands they stand beside did
    bool vehRebuild = parks || (graph && ap->vparks.empty());
    if (!vehRebuild && (graph || drv || terms)) {   // ... or what lies beside a park did: other ways out, other bays
        std::vector<Bay> b;
        layBays(b);
        vehRebuild = b.size() != bays_.size();
        for (size_t i = 0; i < b.size() && !vehRebuild; i++)
            if (dist(b[i].pos, bays_[i].pos) > 0.05f || fabsf(b[i].depth - bays_[i].depth) > 0.01f || fabsf(b[i].rot - bays_[i].rot) > 0.001f) vehRebuild = true;
    }
    if (graph) {
        auto tow = [&](Flight& f, int standId, const char* why) {
            int si = standIndex(standId);
            const Stand& s = ap->stands[si];
            if (f.stand != standId) { f.stand = standId; f.standChanges++; }
            f.ph = Phase::Parked;
            f.tPark = now;
            f.pose.pos = s.parkPos(f.ac->L);
            f.pose.rot = s.rot;
            f.pose.alt = 0;
            f.pose.pitch = f.pose.roll = 0;
            f.pose.flaps = f.pose.spoilers = f.pose.reversers = 0;
            f.pose.gear = true;
            f.v = 0;
            f.note = std::string(why) + s.name;
        };
        auto gone = [&](Flight& f, const char* why) {
            f.eachVehicle([&](int& v) { releaseVeh(v); });
            f.busTrips.clear();
            f.more.clear();
            f.ph = Phase::Done;
            f.tPhase = now;
            f.note = why;
        };
        // every reservation on the old network goes, then the new network
        for (auto& f : flights) {
            releaseAll(f);
            f.restRoute.clear();
            f.restNodes.clear();
            f.gHold = -1;
            f.gSince = 0;
        }
        buildGraph();
        size_t nr = ap->runways.size();
        rwyLock.assign(nr, -1);
        rwyLastRelease.assign(nr, -1e9);
        rwyLastDep.assign(nr, -1e9);
        rwyLastArrCat.assign(nr, 1);
        rwyLastDepCat.assign(nr, 1);
        rwyCross.assign(nr, {});
        rwyDirs.assign(nr, 0);
        standServe.assign(ap->stands.size(), 0);
        for (size_t i = 0; i < ap->stands.size(); i++) standServe[i] = (signed char)ap->standServes(ap->stands[i]);
        for (auto& f : flights) {
            if (!f.ac || f.ph == Phase::Done || f.ph == Phase::Cancelled) continue;
            int si = standIndex(f.stand);
            bool standOk = si >= 0 && standFits(ap->stands[si], f.ac, f.offer >= 0 ? &offers[f.offer] : nullptr);
            switch (f.ph) {
                case Phase::Scheduled:
                    if (!standOk) f.stand = pickStand(f, false);
                    f.rwy = -1;
                    break;
                case Phase::Approach:
                case Phase::GoAround:
                    f.ph = Phase::Holding;
                    f.holdFrom = now;
                    f.notBefore = now + 120;
                    f.note = "SENT BACK TO THE HOLD: THE AIRFIELD WAS CHANGED";
                    [[fallthrough]];
                case Phase::Holding:
                    if (!standOk) f.stand = -1;   // the hold finds it another one
                    f.rwy = -1;
                    break;
                case Phase::Rollout:
                case Phase::TaxiIn: {
                    int to = standOk && !standHolder(f.stand, f.id) ? f.stand : pickStand(f, true);
                    if (to >= 0) tow(f, to, "TOWED TO ITS STAND WHILE THE AIRFIELD WAS CHANGED: ");
                    else gone(f, "THE AIRFIELD WAS CHANGED AND NO STAND IS FREE: TOWED AWAY");
                    break;
                }
                case Phase::Parked:
                case Phase::PushWait:
                    if (si >= 0) {   // stays on its stand, wherever the stand is now
                        Vec2 was = f.pose.pos;
                        float wasRot = f.pose.rot;
                        f.pose.pos = ap->stands[si].parkPos(f.ac->L);
                        f.pose.rot = ap->stands[si].rot;
                        if (dist(was, f.pose.pos) > 0.5f || fabsf(wasRot - f.pose.rot) > 0.01f) {
                            // the stand was moved: the vehicles at the old place come again
                            if (f.vStairs >= 0) { releaseVeh(f.vStairs); if (!f.doorsClosed) f.connected = false; }
                            for (auto& d : f.more) if (d.vStairs >= 0) { releaseVeh(d.vStairs); d.up = false; }
                            releaseVeh(f.vFuel);
                            releaseVeh(f.vBags);
                            releaseVeh(f.vTug);
                        }
                    } else {
                        int to = pickStand(f, true);
                        if (to >= 0) {
                            Phase was = f.ph;
                            tow(f, to, "ITS STAND WAS REMOVED: TOWED TO ");
                            f.ph = was;
                            if (!f.doorsClosed) { f.bridge = 0; f.connected = false; }
                        } else gone(f, "ITS STAND WAS REMOVED AND NO OTHER IS FREE: TOWED AWAY");
                    }
                    break;
                default:   // pushing back, taxiing out, lined up, taking off or climbing away
                    gone(f, "THE AIRFIELD WAS CHANGED: COUNTED AS DEPARTED");
                    break;
            }
            if (f.ph == Phase::Done) f.rwy = -1;
        }
        buildRwyRel();
        chooseRunway(true);
    }
    if (terms) {   // which flights a stand takes depends on its gates
        standServe.assign(ap->stands.size(), 0);
        for (size_t i = 0; i < ap->stands.size(); i++) standServe[i] = (signed char)ap->standServes(ap->stands[i]);
    }
    if (vehRebuild) {
        // what the vehicles had in hand is finished at once: a bus load of arriving passengers is at
        // the terminal, one of departing passengers is aboard
        for (auto& f : flights) {
            for (auto& t : f.busTrips) if (t.board) f.brdDone += t.n;
            f.busTrips.clear();
            if (f.streamDeb >= 0 && f.vBus >= 0 && f.debLoad > 0) {   // a bus at the stairs, filling up
                f.debBase += f.debLoad;
                f.deb = (float)f.debBase;
                f.debLoad = 0;
                f.streamDeb = -1;
            }
            for (auto& d : f.more) if (d.stream >= 0 && d.vBus >= 0 && d.load > 0) { f.debBase += d.load; f.deb = (float)f.debBase; d.load = 0; d.stream = -1; }
            if (f.debBase > 0 && f.debBase >= f.paxIn && !f.crewOff) { f.crewOff = true; f.tDebEnd = now + 40; }
            if (f.gateLoad > 0) {   // a bus at the bus gate, filling up
                f.brdDone += f.gateLoad;
                f.gateBase += f.gateLoad;
                f.gateLoad = 0;
            }
            if (f.streamGate >= 0 && f.busBoard) { streams[f.streamGate].open = false; f.streamGate = -1; }
            if (f.vStairs >= 0 && !f.doorsClosed) f.connected = false;   // the stair truck comes again
            f.eachVehicle([](int& v) { v = -1; });
            for (auto& d : f.more) d.up = d.up && d.vStairs < 0 && f.bridge > 0;
        }
        buildVehicles();
    } else if (graph || drv || terms) drive.build(*ap);   // the vehicles keep going; their new ways go round what is there now
    // (the gate of every flight is looked up again on the passengers' next tick)
    if (terms) paxRehome();
    planVer_++;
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
    size_t nr = ap->runways.size();
    rwyLock.assign(nr, -1);
    rwyLastRelease.assign(nr, -1e9);
    rwyLastDep.assign(nr, -1e9);
    rwyLastArrCat.assign(nr, 1);
    rwyLastDepCat.assign(nr, 1);
    rwyCross.assign(nr, {});
    rwyDirs.assign(nr, 0);
    buildRwyRel();
    chooseRunway(true);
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
                if (perDay >= airlineStands * 7 || offers[i].active || offers[i].night || offers[i].hubOnly || !offers[i].open) continue;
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
    {   // the widest wings that may cross a junction: those of the biggest stand
        char big = 'C';
        for (auto& s : ap->stands) big = std::max(big, s.code);
        clearMax_ = std::max(24.0f, codeMaxSpan(big) * 0.5f + 12.0f);
    }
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
    } else if (s.use != 1 && !(gaShare && s.boarding != Boarding::Jetway)) return false;   // private aircraft: their own stands, or a free one without a bridge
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
        if (!o && s.use != 1 && !freeFor((int)i, nowFree ? now : f.sta, f.sdt, f.id)) continue;   // (a private aircraft is never in the way of the airlines)
        c.push_back({standScore(s, o ? o->want : -1) - (s.id == f.stand ? 5000.0f : 0.0f) + (!o && s.use != 1 ? 50000.0f : 0.0f), s.id});   // keep the planned stand when it is still good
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

// ---------------------------------------------------------------- the runways (the tower)

int wakeCat(const AircraftInfo* ac) {
    if (!ac) return 1;
    if (ac->seats > 700) return 3;                          // the A380
    if (ac->kind == 'w' || ac->code >= 'D') return 2;       // wide-bodies
    if (ac->kind == 'g' || ac->code <= 'B') return 0;
    return 1;
}
const char* wakeName(int cat) { return cat >= 3 ? "SUPER" : cat == 2 ? "HEAVY" : cat == 1 ? "MEDIUM" : "LIGHT"; }
static const int kArrSep[4][4] = {{75, 75, 75, 75}, {120, 75, 75, 75}, {150, 120, 90, 90}, {180, 150, 120, 90}};
static const int kDepSep[4][4] = {{60, 60, 60, 60}, {90, 60, 60, 60}, {120, 120, 90, 90}, {180, 120, 120, 90}};
int arrivalSpacing(int l, int f) { return kArrSep[std::max(0, std::min(3, l))][std::max(0, std::min(3, f))]; }
int departureSpacing(int l, int f) { return kDepSep[std::max(0, std::min(3, l))][std::max(0, std::min(3, f))]; }

const char* Sim::rwyModeName(int m) {
    static const char* const n[RM_COUNT] = {"AUTO", "MIXED", "ARRIVALS", "DEPARTURES", "CLOSED"};
    return m >= 0 && m < RM_COUNT ? n[m] : "?";
}

int Sim::rwyModeOf(int ri) const {
    if (ri < 0 || ri >= (int)ap->runways.size()) return RM_AUTO;
    auto it = rwyModes.find(ap->runways[ri].id);
    return it == rwyModes.end() ? RM_AUTO : it->second;
}

void Sim::setRwyMode(int ri, int mode) {
    if (ri < 0 || ri >= (int)ap->runways.size() || mode < 0 || mode >= RM_COUNT) return;
    if (mode == RM_AUTO) rwyModes.erase(ap->runways[ri].id);
    else rwyModes[ap->runways[ri].id] = mode;
    chooseRunway(true);
    saveState();
}

std::string Sim::rwyEndName(int ri, int dir) const {
    if (ri < 0 || ri >= (int)ap->runways.size()) return "?";
    const std::string& n = ap->runways[ri].name;
    size_t sl = n.find('/');
    if (sl == std::string::npos) return n;
    return dir == 0 ? n.substr(0, sl) : n.substr(sl + 1);
}

std::string Sim::runwayName() const {
    std::string out;
    for (size_t ri = 0; ri < rwyUse.size(); ri++) {
        if (!rwyUse[ri]) continue;
        if (!out.empty()) out += "  ";
        out += rwyEndName((int)ri, rwyDirs[ri]) + (rwyUse[ri] == 3 ? "" : rwyUse[ri] == 1 ? " ARR" : " DEP");
    }
    return out.empty() ? "NO RUNWAY" : "RWY " + out;
}

void Sim::buildRwyRel() {
    size_t n = ap->runways.size();
    rwyRel_.assign(n * n, 0);
    for (size_t i = 0; i < n; i++)
        for (size_t j = i + 1; j < n; j++) {
            int r = runwayRelationOf(ap->runways[i], ap->runways[j]);
            rwyRel_[i * n + j] = rwyRel_[j * n + i] = (signed char)r;
        }
}

int Sim::rwyRelation(int ri, int rj) const {
    size_t n = ap ? ap->runways.size() : 0;
    if (ri < 0 || rj < 0 || ri == rj || (size_t)ri >= n || (size_t)rj >= n || rwyRel_.size() != n * n) return 0;
    return rwyRel_[ri * n + rj];
}

std::string Sim::rwyRelationText(int ri, int rj) const { return runwayRelationName(rwyRelation(ri, rj)); }

// Aircraft land and take off into the wind: every runway in its own direction, parallel runways the
// same way. A runway turns round only while nobody is landing on it, taking off or taxiing to it.
// What each runway is used for: the COO's setting; AUTO takes the group of parallel runways that
// suits the wind best - one runway does both, of two or more the one nearest the stands takes the
// departures and the others the arrivals (their traffic crosses the departure runway, the tower
// fits that in between two take-offs). The other AUTO runways stay unused.
void Sim::chooseRunway(bool force) {
    size_t n = ap->runways.size();
    if (rwyDirs.size() != n) rwyDirs.assign(n, 0);
    rwyUse.assign(n, 0);
    Vec2 from = dirOfHeading(windDir);
    std::vector<int> group(n, -1);
    int ng = 0;
    for (size_t i = 0; i < n; i++) {
        if (group[i] >= 0) continue;
        group[i] = ng;
        for (size_t j = i + 1; j < n; j++)
            if (group[j] < 0 && fabsf(dot(ap->runways[i].dir(), ap->runways[j].dir())) > cosf(rad(15.0f))) group[j] = ng;
        ng++;
    }
    auto inUse = [&](int ri) {
        for (auto& f : flights)
            if (f.rwy == ri && ((f.ph >= Phase::Approach && f.ph <= Phase::Rollout) || (f.ph >= Phase::Pushback && f.ph <= Phase::Takeoff))) return true;
        return false;
    };
    std::vector<float> score(ng, -1e9f);
    for (int g = 0; g < ng; g++) {
        int lead = -1;
        bool busy = false;
        for (size_t i = 0; i < n; i++)
            if (group[i] == g) { if (lead < 0) lead = (int)i; busy = busy || inUse((int)i); }
        Vec2 ax = ap->runways[lead].dir();
        float head = dot(from, ax) * windSpd;   // headwind towards b of the lead runway
        int cur = rwyDirs[lead];
        float curHead = cur == 0 ? head : -head;
        int want = head >= 0 ? 0 : 1;
        if (!force && (busy || curHead > -2.5f)) want = cur;   // keep it: in use, or not enough tailwind to turn round
        float best = 0;
        for (size_t i = 0; i < n; i++) {
            if (group[i] != g) continue;
            bool same = dot(ap->runways[i].dir(), ax) > 0;
            rwyDirs[i] = same ? want : 1 - want;
            if (runwayUsable((int)i) && rwyModeOf((int)i) != RM_CLOSED)
                best = std::max(best, (want == 0 ? head : -head) + ap->runways[i].length() * 0.0004f + 100.0f);
        }
        score[g] = best;
    }
    // the stands' middle: which runway of a group lies nearest the apron
    Vec2 sc{0, 0};
    for (auto& s : ap->stands) sc += s.pos;
    if (!ap->stands.empty()) sc = sc / (float)ap->stands.size();
    int prim = -1;
    for (int g = 0; g < ng; g++) {
        bool autoOne = false;
        for (size_t i = 0; i < n; i++) if (group[i] == g && rwyModeOf((int)i) == RM_AUTO && runwayUsable((int)i)) autoOne = true;
        if (autoOne && score[g] > 0 && (prim < 0 || score[g] > score[prim])) prim = g;
    }
    std::vector<int> autoPrim;
    for (size_t i = 0; i < n; i++) {
        if (!runwayUsable((int)i)) continue;
        switch (rwyModeOf((int)i)) {
            case RM_MIXED: rwyUse[i] = 3; break;
            case RM_ARR: rwyUse[i] = 1; break;
            case RM_DEP: rwyUse[i] = 2; break;
            case RM_CLOSED: break;
            default: if (group[i] == prim) autoPrim.push_back((int)i); break;
        }
    }
    if (autoPrim.size() == 1) rwyUse[autoPrim[0]] = 3;
    else if (autoPrim.size() > 1) {
        int inner = autoPrim[0];
        for (int ri : autoPrim)
            if (distPointSeg(sc, ap->runways[ri].a, ap->runways[ri].b) < distPointSeg(sc, ap->runways[inner].a, ap->runways[inner].b)) inner = ri;
        for (int ri : autoPrim) rwyUse[ri] = ri == inner ? 2 : 1;
    }
    // nobody left for arrivals (or departures): the best AUTO runway takes them as well
    for (int bit : {1, 2}) {
        bool any = false;
        for (size_t i = 0; i < n; i++) if (rwyUse[i] & bit) any = true;
        if (any) continue;
        int pick = -1;
        for (size_t i = 0; i < n; i++) {
            if (!runwayUsable((int)i) || rwyModeOf((int)i) != RM_AUTO) continue;
            if (pick < 0 || score[group[i]] > score[group[pick]]) pick = (int)i;
        }
        if (pick >= 0) rwyUse[pick] |= bit;
    }
}

int Sim::rwyQueue(int ri, bool arrivals) const {
    int q = 0;
    for (auto& f : flights) {
        if (f.rwy != ri) continue;
        if (arrivals ? f.ph == Phase::Approach : (f.ph >= Phase::Pushback && f.ph <= Phase::LineUp)) q++;
    }
    return q;
}

int Sim::rwyCrossings(int ri) const {
    int q = 0;
    for (auto& f : flights)
        for (auto& x : f.xings)
            if (x.rwy == ri && !x.done && (x.cleared || x.since > 0)) q++;
    return q;
}

std::string Sim::rwyStatus(int ri) const {
    if (ri < 0 || ri >= (int)rwyLock.size()) return "";
    if (rwyLock[ri] >= 0)
        if (const Flight* g = flightById(rwyLock[ri])) {
            const char* what = g->ph == Phase::Rollout || g->ph == Phase::TaxiIn ? "LANDED" : g->ph == Phase::Approach ? "LANDING" : g->ph == Phase::LineUp ? "LINING UP" : "TAKING OFF";
            return std::string(what) + ": " + g->call;
        }
    if (ri < (int)rwyCross.size() && !rwyCross[ri].empty())
        if (const Flight* g = flightById(rwyCross[ri][0])) return "CROSSING: " + g->call;
    return rwyUse.size() > (size_t)ri && rwyUse[ri] ? "FREE" : "NOT IN USE";
}

// Somebody else is landing or taking off on the runway, or on one that crosses it.
bool Sim::rwyBusy(int ri, int self, std::string* why) const {
    for (size_t rj = 0; rj < rwyLock.size(); rj++) {
        if ((int)rj != ri && rwyRelation(ri, (int)rj) != 1) continue;
        int h = rwyLock[rj];
        if (h < 0 || h == self) continue;
        const Flight* g = flightById(h);
        if (!g) continue;
        if (why) *why = (int)rj == ri ? "RUNWAY OCCUPIED BY " + g->call : "RWY " + rwyEndName((int)rj, rwyDirs[rj]) + " THAT CROSSES IT IS IN USE BY " + g->call;
        return true;
    }
    return false;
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
                f.livery = airline(f.airline).livery;
                char b[24];
                snprintf(b, sizeof b, "%s%d", airline(f.airline).code, 900 + (int)si);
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
            f.livery = airline(o.airline).livery;
            char b[24];
            snprintf(b, sizeof b, "%s%d", airline(o.airline).code, o.num + k);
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

// The radius an aircraft of that code letter turns on at taxi speed: the centreline radius of a
// taxiway curve (ICAO Annex 14 / Doc 9157 design figures). A shallow turn - a rapid exit off the
// runway - is flown wider.
float taxiTurnRadius(char code) {
    switch (code) {
        case 'A': return 12.0f;
        case 'B': return 16.0f;
        case 'C': return 25.0f;
        case 'D': return 35.0f;
        case 'E': return 40.0f;
        default: return 45.0f;
    }
}

// Every corner of a ground path becomes a circular arc, as wide as the aircraft turns. Two bends at
// the ends of one leg share it (each gets its part of what it would like); a bend next to a straight
// point may use nearly all of the leg. map: old point index -> new one (a corner -> the middle of its
// arc). after: per new point, the speed limit of the piece that starts there (an arc takes the slower
// of its two legs).
void filletPath(const std::vector<Vec2>& in, const std::vector<float>& sv, float R0, std::vector<Vec2>& out, std::vector<int>& map, std::vector<float>& after) {
    size_t n = in.size();
    out.clear();
    after.clear();
    map.assign(n, 0);
    auto speed = [&](size_t seg) { return seg < sv.size() ? sv[seg] : 12.0f; };
    auto push = [&](Vec2 p, float v) {
        if (!out.empty() && dist(out.back(), p) < 0.05f) { after.back() = v; return; }
        out.push_back(p);
        after.push_back(v);
    };
    // what every corner would like: its turn and the length of leg the arc takes on either side
    std::vector<float> th(n, 0.0f), want(n, 0.0f), segL(n, 0.0f);
    for (size_t i = 0; i + 1 < n; i++) segL[i] = dist(in[i], in[i + 1]);
    for (size_t i = 1; i + 1 < n; i++) {
        Vec2 a = in[i] - in[i - 1], b = in[i + 1] - in[i];
        if (segL[i - 1] < 0.05f || segL[i] < 0.05f) continue;
        float t = fabsf(atan2f(cross(a, b), dot(a, b)));
        if (t < 0.035f || t > 2.9f) continue;   // straight on, or turning round (a U-turn is built as it is)
        th[i] = t;
        want[i] = R0 * std::min(4.0f, std::max(1.0f, 0.785f / t)) * tanf(t * 0.5f);   // a shallow turn is taken wider
    }
    // a leg that is too short for both its bends: each gets its share
    std::vector<float> scale(n, 1.0f);
    for (size_t j = 0; j + 1 < n; j++) {
        float need = want[j] + want[j + 1], have = segL[j] * 0.96f;
        if (need > have && need > 0) {
            float k = have / need;
            scale[j] = std::min(scale[j], k);
            scale[j + 1] = std::min(scale[j + 1], k);
        }
    }
    for (size_t i = 0; i < n; i++) {
        if (i == 0 || i + 1 == n || th[i] <= 0) { push(in[i], speed(i)); map[i] = (int)out.size() - 1; continue; }
        Vec2 a = in[i] - in[i - 1], b = in[i + 1] - in[i];
        float tn = tanf(th[i] * 0.5f), t = want[i] * scale[i], R = t / tn;
        if (R < 3.0f) { push(in[i], speed(i)); map[i] = (int)out.size() - 1; continue; }
        float la = segL[i - 1], lb = segL[i];
        Vec2 ua = a / la, ub = b / lb;
        float side = cross(a, b) > 0 ? 1.0f : -1.0f;
        Vec2 p1 = in[i] - ua * t, c = p1 + perp(ua) * (R * side);
        float vArc = std::min(speed(i - 1), speed(i));
        int m = std::max(2, (int)ceilf(th[i] / 0.14f));
        push(p1, vArc);
        Vec2 r0 = p1 - c;
        for (int k = 1; k < m; k++) {
            float ang = side * th[i] * (float)k / (float)m, cs = cosf(ang), sn = sinf(ang);
            push(c + Vec2{r0.x * cs - r0.y * sn, r0.x * sn + r0.y * cs}, vArc);
            if (k == m / 2) map[i] = (int)out.size() - 1;
        }
        push(in[i] + ub * t, speed(i));
        if (m / 2 == 0) map[i] = (int)out.size() - 1;
    }
}

void Sim::finishPath(Flight& f, float w, const std::vector<float>* sv) {
    {   // round the corners: the aircraft turns on an arc instead of pivoting at the junction
        std::vector<float> v0 = sv ? *sv : std::vector<float>(f.path.size(), 12.0f);
        std::vector<Vec2> out;
        std::vector<float> after;
        float R = taxiTurnRadius(f.ac ? f.ac->code : 'C') * (f.reverse ? 0.6f : 1.0f);   // a tug pushes it round tighter
        filletPath(f.path, v0, R, out, f.pmap, after);
        f.path = out;
        f.segV.assign(after.begin(), after.end());   // one per point: the last one starts no piece (cut below)
    }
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
    for (auto& x : f.xings) if (x.cleared && !x.done) dropCross(x.rwy, f.id);
    f.xings.clear();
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

// ---------------------------------------------------------------- runway crossings

// How many runways (other than its own) a taxi route goes across.
int Sim::routeCrossings(const std::vector<RouteStep>& r, int own) const {
    int n = 0;
    for (size_t ri = 0; ri < ap->runways.size(); ri++) {
        if ((int)ri == own) continue;
        const Runway& rw = ap->runways[ri];
        float hw = rw.width * 0.5f + 40.0f;
        bool hit = false;
        for (auto& st : r) {
            const Edge& e = edges[st.edge];
            if (e.rwy >= 0) { if (e.rwy == (int)ri) hit = true; continue; }
            for (size_t k = 0; k + 1 < e.pts.size() && !hit; k++)
                if (segSegDist(e.pts[k], e.pts[k + 1], rw.a, rw.b) < hw) hit = true;
            if (hit) break;
        }
        n += hit;
    }
    return n;
}

// Every place where the flight's path goes through a runway strip: not the part where it lands and
// rolls out (an arrival, at the start) or lines up (a departure, from its holding point on) - that is
// the runway it was cleared for. The rest are crossings, each one cleared by the tower.
void Sim::findCrossings(Flight& f, bool arrival) {
    for (auto& x : f.xings) if (x.cleared && !x.done) dropCross(x.rwy, f.id);
    f.xings.clear();
    if (f.path.size() < 2 || f.cum.size() != f.path.size()) return;
    float total = f.cum.back(), L = f.ac ? f.ac->L : 40.0f;
    std::vector<RwyCrossing> all;
    for (size_t ri = 0; ri < ap->runways.size(); ri++) {
        const Runway& r = ap->runways[ri];
        float hw = r.width * 0.5f + 40.0f;
        bool in = false;
        float sIn = 0;
        for (float sv = 0;; sv += 3.0f) {
            float ss = std::min(sv, total);
            bool now_in = distPointSeg(pathPoint(f, ss), r.a, r.b) < hw;
            if (now_in && !in) { in = true; sIn = ss; }
            else if (!now_in && in) { in = false; RwyCrossing x; x.rwy = (int)ri; x.sIn = sIn; x.sOut = ss; all.push_back(x); }
            if (ss >= total) break;
        }
        if (in) { RwyCrossing x; x.rwy = (int)ri; x.sIn = sIn; x.sOut = total; all.push_back(x); }
    }
    float ownEnd = -1;
    if (arrival)
        for (auto& x : all) if (x.rwy == f.rwy && x.sIn <= 0.25f * L + 5.0f) ownEnd = std::max(ownEnd, x.sOut);
    for (auto& x : all) {
        if (arrival && x.sIn < ownEnd) continue;                 // landing, rolling out, backtracking
        if (!arrival && x.sOut > f.sHold + 1.0f) continue;       // lining up
        f.xings.push_back(x);
    }
    std::sort(f.xings.begin(), f.xings.end(), [](const RwyCrossing& a, const RwyCrossing& b) { return a.sIn < b.sIn; });
}

void Sim::dropCross(int ri, int flightId) {
    if (ri < 0 || ri >= (int)rwyCross.size()) return;
    auto& v = rwyCross[ri];
    v.erase(std::remove(v.begin(), v.end(), flightId), v.end());
}

// May the flight cross the runway now? Nobody landing or taking off on it (or on a runway that
// crosses it), and no landing aircraft due before the crossing aircraft is clear of it again.
bool Sim::crossClear(const Flight& f, const RwyCrossing& x, std::string& why) const {
    std::string nm = "RWY " + rwyEndName(x.rwy, rwyDirs[x.rwy]);
    std::string busy;
    if (rwyBusy(x.rwy, f.id, &busy)) { why = "HOLDING SHORT OF " + nm + ": " + busy; return false; }
    double tCross = (x.sOut + f.ac->L * 0.5f - f.s) / 7.0 + 8.0;
    for (auto& o : flights) {
        if (o.ph != Phase::Approach || o.rwy < 0 || (o.rwy != x.rwy && rwyRelation(x.rwy, o.rwy) != 1)) continue;
        if (etaThreshold(o) < tCross + 25) { why = "HOLDING SHORT OF " + nm + ": " + o.call + " IS LANDING"; return false; }
    }
    for (auto& o : flights)
        if (o.id != f.id && o.rwy == x.rwy && o.ph == Phase::LineUp) { why = "HOLDING SHORT OF " + nm + ": " + o.call + " IS LINING UP"; return false; }
    return true;
}

std::string Sim::groundDump(int id) const {
    const Flight* f = flightById(id);
    if (!f) return "?";
    std::string o = TextFormat("%s %s s=%.1f/%.1f stop=%.1f rev=%d:", f->call.c_str(), phaseName(f->ph), f->s, f->cum.empty() ? 0.0f : f->cum.back(), f->sStop, (int)f->reverse);
    for (auto& ev : f->nodes) {
        const Node& n = nodes[ev.node];
        const Flight* w = n.owner >= 0 ? flightById(n.owner) : nullptr;
        o += TextFormat(" [n%d (%.0f,%.0f) s%.0f%s%s %s deg%d]", ev.node, n.p.x, n.p.y, ev.s, ev.locked ? " L" : "", ev.passed ? " P" : "", w ? w->call.c_str() : "-",
                        (int)n.edges.size());
    }
    return o;
}

bool Sim::junctionNode(int n) const { return nodes[n].edges.size() >= 3 || nodes[n].stand >= 0 || nodes[n].rwy >= 0; }

const Flight* Sim::junctionTaken(int n, const Flight& f) const {
    int own = nodes[n].owner;
    if (own == f.id) return nullptr;
    if (own >= 0)
        if (const Flight* o = flightById(own)) return o;
    // nobody holds it, but an aircraft may stand on it (pushed back there, or stopped behind
    // traffic): its nose, tail or wings are in the way of anyone crossing
    for (auto& g : flights) {
        if (g.id == f.id || !onGround(g) || g.ph == Phase::Parked || g.ph == Phase::PushWait) continue;
        if (dist(g.pose.pos, nodes[n].p) >= std::max(g.ac->L, g.ac->span) * 0.5f + 10.0f) continue;
        // it waits for this one itself: the earlier flight goes first
        if (g.v < 0.1f && !g.wait.empty() && f.id < g.id && g.wait.find(f.call) != std::string::npos) continue;
        return &g;
    }
    return nullptr;
}

// Moves an aircraft along its path: it slows for bends, takes the taxi junctions ahead a block at a
// time (first come, first served), keeps its distance behind traffic, and stops at sStop.
// A block is a junction and the ones after it that are too close to stop between - the aircraft's
// length, the room its tail needs to clear the junction behind, and the wings of the widest aircraft
// that may cross the one ahead: on a lane where the stands' lead-ins join every 10-60 m, a wide-body
// takes several at once. It takes all of them or none, and none that another aircraft still stands
// on. So it never stops with its nose or tail in a junction it has not got, and two aircraft never
// each hold a junction the other needs.
void Sim::yieldBeyond(Flight& f, float limit) {
    for (auto& ev : f.nodes) {
        if (!ev.locked || ev.passed || ev.s <= limit) continue;
        if (nodes[ev.node].owner == f.id) nodes[ev.node].owner = -1;
        ev.locked = false;
    }
}

// Aircraft on the ground that wait for each other in a ring and have done so for five minutes: whatever
// led to it, the one that only has to give way at a junction (else behind another one) goes through.
void Sim::breakLocks() {
    auto waitsFor = [&](const Flight& f) -> Flight* {
        if (f.wait.empty() || f.v > 0.1f || now - f.waitSince < 300) return nullptr;
        for (auto& g : flights)
            if (g.id != f.id && onGround(g) && f.wait.find(g.call) != std::string::npos) return &g;
        return nullptr;
    };
    for (auto& f : flights) {
        if (!onGround(f) || f.ph == Phase::Parked || now < f.through) continue;
        std::vector<Flight*> ring;
        Flight* g = &f;
        for (int k = 0; k < 24 && g; k++) {
            if (std::find(ring.begin(), ring.end(), g) != ring.end()) break;
            ring.push_back(g);
            g = waitsFor(*g);
        }
        if (!g || g != &f) continue;   // (the ring must close at this one)
        Flight* go = nullptr;
        for (const char* what : {"GIVING WAY", "BEHIND"})
            for (Flight* r : ring) if (!go && r->wait.rfind(what, 0) == 0) go = r;
        if (go) { go->through = now + 90; go->note = "WAITED FOR EACH OTHER WITH " + f.call + ": THE TOWER LETS IT THROUGH"; }
        return;
    }
}

void Sim::follow(Flight& f, float h, float vmax, float brake) {
    float L = f.ac->L, w = 0.25f * L;
    // How far it may go at all for now: to the line where it holds short of a runway. A junction behind that
    // line - the one in the middle of the runway first of all - is not taken before the runway is.
    float reach = f.ph == Phase::TaxiOut ? f.sHold : 1e9f;
    for (auto& x : f.xings) if (!x.done && !x.cleared) { reach = std::min(reach, x.sIn - L * 0.5f - 3.0f); break; }
    if (reach < 1e8f) yieldBeyond(f, reach + L * 0.5f + 4.0f);
    const bool through = now < f.through;
    float stop = f.sStop;
    std::string why;
    float bd = f.v * f.v / (2 * brake);
    float back = std::max(L * 0.5f + 15.0f, std::max(L, f.ac->span) * 0.5f + 10.0f);   // its tail and wings clear of a junction
    float gapNeed = back + L * 0.5f + clearMax_;   // the least room between two junctions to wait in

    for (size_t k = 0; k < f.nodes.size(); k++) {
        NodeEvent& ev = f.nodes[k];
        if (ev.passed) continue;
        if (f.s > ev.s + back) {
            if (nodes[ev.node].owner == f.id) nodes[ev.node].owner = -1;
            ev.passed = true;
            continue;
        }
        if (ev.locked) continue;
        if (ev.s - f.s > bd + L * 0.5f + 70 || ev.s > reach + L * 0.5f + 4.0f) break;
        // the block: an exit from the runway is taken alone (it must not stop on the runway for one
        // further on)
        size_t last = k;
        if (junctionNode(ev.node) && nodes[ev.node].rwy < 0) {
            float lastS = ev.s;
            for (size_t j = k + 1; j < f.nodes.size(); j++) {
                if (f.nodes[j].s - lastS >= gapNeed || f.nodes[j].s > reach + L * 0.5f + 4.0f) break;
                if (junctionNode(f.nodes[j].node)) { last = j; lastS = f.nodes[j].s; }
            }
        }
        const Flight* o = nullptr;
        for (size_t j = k; j <= last && !o && !through; j++)
            if (!f.nodes[j].locked) o = junctionTaken(f.nodes[j].node, f);
        if (!o) {
            for (size_t j = k; j <= last; j++) {
                nodes[f.nodes[j].node].owner = f.id;
                f.nodes[j].locked = true;
            }
            k = last;
            continue;
        }
        // wait short of the block by more than half the other's wingspan: its wingtips sweep that
        // far to the side when it crosses
        float lim = ev.s - (L * 0.5f + std::max(24.0f, o->ac->span * 0.5f + 12.0f));
        if (lim < stop) { stop = std::max(lim, f.s); why = "GIVING WAY TO " + o->call + " AT A TAXI JUNCTION"; }
        break;
    }
    for (auto& g : flights) {
        if (through) break;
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

    // runways on the way: hold short of each one until the tower clears the crossing
    for (auto& x : f.xings) {
        if (x.done) continue;
        if (f.s - L * 0.5f > x.sOut + 2.0f) {   // the tail is clear of the strip
            if (x.cleared) dropCross(x.rwy, f.id);
            x.done = true;
            continue;
        }
        float hold = x.sIn - L * 0.5f - 3.0f;
        // Only who is first at the line may cross: behind an aircraft that waits for this runway (or anything
        // else that stops it before the line) a clearance would hold up the one in front for ever.
        const bool first = stop > hold - 1.0f;
        if (x.cleared && !first && f.s < hold + 1.0f && f.v < 0.1f) {
            dropCross(x.rwy, f.id);
            x.cleared = false;
            x.since = 0;
        }
        if (x.cleared) continue;
        if (hold - f.s > bd + 60.0f || !first) break;      // not there yet
        std::string w2;
        // room for it on the other side? Nobody stops on a runway (after ten minutes it goes all the same)
        const Flight* beyond = nullptr;
        if (x.since <= 0 || now - x.since < 600)
            for (auto& g : flights) {
                if (beyond || g.id == f.id || !onGround(g) || g.v > 0.5f || g.ph == Phase::Parked || g.ph == Phase::PushWait || g.ph == Phase::LineUp || g.ph == Phase::Takeoff) continue;
                if (g.wait.find(f.call) != std::string::npos) continue;
                for (float u = x.sIn; u < x.sOut + L * 0.5f + 12 && !beyond; u += 6)
                    if (dist(pathPoint(f, u), g.pose.pos) < g.ac->L * 0.5f + 8) beyond = &g;
            }
        if (beyond) w2 = "HOLDING SHORT OF RWY " + rwyEndName(x.rwy, rwyDirs[x.rwy]) + ": NO ROOM BEHIND IT YET (" + beyond->call + ")";
        else if (crossClear(f, x, w2)) {
            x.cleared = true;
            rwyCross[x.rwy].push_back(f.id);
            continue;
        }
        if (x.since <= 0) x.since = now;
        if (hold < stop) { stop = std::max(hold, f.s); why = w2; }
        break;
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
bool Sim::planArrival(Flight& f, bool commit, const Flight* holder, bool* noHold, int ri, float* cost) {
    if (noHold) *noHold = false;
    int si = standIndex(f.stand);
    if (si < 0 || standNode[si] < 0) { setWait(f, "STAND HAS NO TAXI PATH"); return false; }
    if (ri < 0) {
        // the runway open for arrivals with the shortest way to the stand
        int best = -1;
        float bc = 1e30f;
        bool anyNoHold = false;
        std::string keep = f.wait, firstWhy;
        double ks = f.waitSince;
        for (size_t r = 0; r < rwyUse.size(); r++) {
            if (!(rwyUse[r] & 1)) continue;
            float c = 0;
            bool nh = false;
            if (planArrival(f, false, holder, &nh, (int)r, &c)) { if (c < bc) { bc = c; best = (int)r; } }
            else { if (firstWhy.empty()) firstWhy = f.wait; anyNoHold = anyNoHold || nh; }
        }
        f.wait = keep;
        f.waitSince = ks;
        if (best < 0) {
            if (noHold) *noHold = anyNoHold;
            setWait(f, firstWhy.empty() ? "NO RUNWAY IS OPEN FOR ARRIVALS" : firstWhy);
            return false;
        }
        return planArrival(f, commit, holder, noHold, best, cost);
    }
    int sn = standNode[si], dirR = ri < (int)rwyDirs.size() ? rwyDirs[ri] : 0;
    Vec2 T, d;
    float Lr;
    runwayGeom(ri, dirR, T, d, Lr);
    const Runway& rw = ap->runways[ri];
    const Stand& st = ap->stands[si];
    float L = f.ac->L, w = 0.25f * L;
    LandingRoll lr = landingRoll(f.ac->vapp, Lr);
    float td = lr.td, vba = lr.vba;
    float taxiV0 = f.ac->code >= 'D' ? 10.0f : 12.0f;

    struct Cand { int node; float c; std::vector<RouteStep> r; float decel; bool back; float stopC; float vex; };
    // the speed it can turn off at: the first taxi path's speed limit, and its bends as follow() takes them
    auto exitSpeed = [&](const Cand& c) {
        if (c.r.empty()) return 7.0f;
        const Edge& e = edges[c.r[0].edge];
        int nxt = c.r[0].fwd ? e.b : e.a;
        float v = e.rwy >= 0 ? 15.0f : (nodes[nxt].stand >= 0 || e.width < 16) ? 7.0f : taxiV0;
        std::vector<Vec2> p{nodes[c.node].p - d * 200.0f};
        if (c.r[0].fwd) p.insert(p.end(), e.pts.begin(), e.pts.end());
        else p.insert(p.end(), e.pts.rbegin(), e.pts.rend());
        float run = 0;
        for (size_t i = 1; i + 1 < p.size() && run < 80; i++) {
            Vec2 a = p[i] - p[i - 1], b = p[i + 1] - p[i];
            float la = len(a), lb = len(b), th = fabsf(atan2f(cross(a, b), dot(a, b)));
            if (i > 1) run += la;
            if (la < 0.05f || lb < 0.05f || th < 0.05f) continue;
            float R = std::min(la, lb) / (2 * tanf(std::min(th, 3.0f) * 0.5f));
            R = std::max(6.0f, std::min(R, 2 * w / th));
            v = std::min(v, std::max(2.5f, sqrtf(1.1f * R)));
        }
        return v;
    };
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
        if (findRoute((int)n, sn, c.r, nullptr, -1, taxiWidthNeed(f.ac->code))) { c.vex = exitSpeed(c); all.push_back(c); }
    }
    if (all.empty()) { setWait(f, "NO TAXI ROUTE FROM THE RUNWAY TO STAND " + st.name); return false; }
    std::sort(all.begin(), all.end(), [](const Cand& a, const Cand& b) { return a.c < b.c; });
    // ICAO's three segments: touchdown, 10 s of transition, braking. The first exit ahead that normal
    // braking (1.5-2.2 m/s2) reaches; then firm braking (up to 3 m/s2); then stop, turn round and taxi back.
    float brakeFrom = td + lr.trans + w + 20;   // where braking must be done by, less the braking itself
    auto needDecel = [&](const Cand& c) { return std::max(0.0f, vba * vba - c.vex * c.vex) / (2 * std::max(60.0f, c.c - brakeFrom)); };
    for (auto& c : all)
        if (c.c > td + lr.trans && needDecel(c) <= kBrakeNormal) { c.decel = std::max(kBrakeNormalMin, needDecel(c)); order.push_back(c); }
    for (int k = (int)all.size() - 1; k >= 0; k--)
        if (all[k].c > td + lr.trans && needDecel(all[k]) > kBrakeNormal && needDecel(all[k]) <= kBrakeFirm) { all[k].decel = needDecel(all[k]); order.push_back(all[k]); }
    float stopC = std::min(Lr - 70, td + lr.trans + vba * vba / (2 * kBrakeNormal) + 40);
    for (int k = (int)all.size() - 1; k >= 0 && order.empty(); k--)   // only where no exit lies ahead
        if (all[k].c < stopC - 60) {
            Cand c = all[k];
            c.back = true;
            c.stopC = stopC;
            // a short runway: as hard as it must, up to a full stop with maximum braking
            c.decel = clampf(vba * vba / (2 * std::max(100.0f, stopC - td - lr.trans - 30)), kBrakeNormalMin, 4.0f);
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
    if (cost) {   // the way to the stand, a backtrack, and every runway it has to cross on the way
        float rl = 0;
        for (auto& rs : pick->r) rl += edges[rs.edge].len;
        *cost = rl + (pick->back ? 1200.0f : 0.0f) + 700.0f * (float)routeCrossings(pick->r, ri);
    }
    int hold = -1;
    if (holder) {   // the stand is still occupied: is there a place to wait on the ground?
        hold = holdStep(f, pick->r, *holder, ri);
        if (hold < 0) {
            if (noHold) *noHold = true;
            setWait(f, "STAND " + st.name + " STILL OCCUPIED BY " + holder->call + " - NO ROOM TO WAIT FOR IT ON THE GROUND");
            return false;
        }
    }
    if (!commit) return true;

    f.rwy = ri;
    f.rwyDir = dirR;
    {   // how long it will need the runway
        float dec = pick->decel, toExit = (pick->back ? pick->stopC : pick->c) - td - lr.trans;
        float brakeDist = (vba * vba - 196) / (2 * dec);
        double roll = 10 + (vba - 14) / dec + std::max(0.0f, toExit - brakeDist) / 14.0 + 14;
        if (pick->back) roll = 10 + vba / dec + 30 + (pick->stopC - pick->c) / 12.0 + 16;
        f.tRwyFree = now + (kApproachDist + 220) / (f.ac->vapp + 6.0) + roll;
    }
    f.rollDecel = pick->decel;
    f.rollTrans = lr.trans;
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
    finishPath(f, w, &sv);
    for (auto& rs : f.route) rs.sEnd = f.cum[f.pmap[(int)rs.sEnd]];
    for (auto& ev : f.nodes) ev.s = f.cum[f.pmap[(int)ev.s]];
    f.s = w;
    f.plan = "RWY " + rwyEndName(ri, dirR) + (pick->back ? " > BACKTRACK > " : " > ") + routeNames(f.route) + " > STAND " + st.name;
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
    findCrossings(f, true);
    for (auto& x : f.xings) f.plan += " (CROSSES RWY " + rwyEndName(x.rwy, rwyDirs[x.rwy]) + ")";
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
            if (f.offer >= 0) {
                airlineBook[f.airline].diverted++;
                relate(f.airline, -4, f.call + " HAD TO FLY TO ANOTHER AIRPORT");
            }
            book(L_PEN_DIVERT, 1500);
            today().skyHoldMin += (now - f.holdFrom) / 60.0;
            today().skyHolds++;
            releaseAll(f);
        }
    };
    if (now < f.notBefore) { setWait(f, "FLYING THE CIRCUIT BACK TO FINAL"); return; }
    bool anyArr = false;
    for (int u : rwyUse) if (u & 1) anyArr = true;
    if (!anyArr) {
        bool usable = false;
        for (size_t ri = 0; ri < ap->runways.size(); ri++) if (runwayUsable((int)ri)) usable = true;
        setWait(f, usable ? "NO RUNWAY IS OPEN FOR ARRIVALS (OPERATIONS > RUNWAYS)" : "NO RUNWAY IS CONNECTED TO THE STANDS BY TAXI PATHS");
        giveUp();
        return;
    }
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
        if (soon && !asGood) {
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
    // The runway: of those open for arrivals, the one with the shortest way to the stand (a runway
    // to cross counts as a long way round) that can take it now. One that is much farther is not
    // worth it: then it waits for the near one.
    std::vector<std::pair<float, int>> rc;
    {
        std::string keep = f.wait, firstWhy;
        double ks = f.waitSince;
        for (size_t ri = 0; ri < rwyUse.size(); ri++) {
            if (!(rwyUse[ri] & 1)) continue;
            float c = 0;
            if (planArrival(f, false, waitOnGround ? holder : nullptr, nullptr, (int)ri, &c)) rc.push_back({c, (int)ri});
            else if (firstWhy.empty()) firstWhy = f.wait;
        }
        f.wait = keep;
        f.waitSince = ks;
        if (rc.empty()) { setWait(f, firstWhy); giveUp(); return; }
    }
    std::sort(rc.begin(), rc.end());
    int ri = -1;
    std::string why0;
    for (auto& c : rc) {
        if (c.first > rc[0].first + 2500) break;
        std::string why;
        if (arrivalReady(f, c.second, why)) { ri = c.second; break; }
        if (why0.empty()) why0 = why;
    }
    if (ri < 0) { setWait(f, why0); return; }
    if (!planArrival(f, true, waitOnGround ? holder : nullptr, nullptr, ri)) { giveUp(); return; }
    rwyLastRelease[ri] = now + (f.backtrack ? 90 : 0);
    rwyLastArrCat[ri] = wakeCat(f.ac);
    f.ph = Phase::Approach;
    f.wait.clear();
    if (now - f.holdFrom > 600) { today().skyHolds++; today().skyHoldMin += (now - f.holdFrom) / 60.0; }
    if (f.gHold >= 0) f.note = "LANDS ALTHOUGH STAND " + ap->stands[standIndex(f.stand)].name + " IS STILL OCCUPIED BY " + holder->call + ": WAITS ON THE GROUND";
}

// Can the flight be cleared to approach runway ri now? Spacing behind the previous arrival (wake
// turbulence; on a close parallel runway as well, a dependent parallel staggered), and the runway
// must be empty when it gets there: landings and take-offs before it gone, departures and runway
// crossings that have waited given their gap.
bool Sim::arrivalReady(const Flight& f, int ri, std::string& why) const {
    int cat = wakeCat(f.ac);
    for (size_t rj = 0; rj < rwyLastRelease.size(); rj++) {
        int rel = (int)rj == ri ? -1 : rwyRelation(ri, (int)rj);
        double since = now - rwyLastRelease[rj];
        if (rel == -1 || rel == 2) {
            int sep = arrivalSpacing(rwyLastArrCat[rj], cat);
            if (since < sep) {
                why = sep > 75 ? std::string("WAKE TURBULENCE: ") + TextFormat("%d S", sep) + " BEHIND A " + wakeName(rwyLastArrCat[rj]) + " ON RWY " + rwyEndName((int)rj, rwyDirs[rj])
                               : "SPACING BEHIND THE PREVIOUS ARRIVAL" + std::string(rel == 2 ? " ON THE CLOSE PARALLEL RWY " + rwyEndName((int)rj, rwyDirs[rj]) : "");
                return false;
            }
        } else if (rel == 3 && since < 30) {
            why = "STAGGERED BEHIND THE APPROACH TO THE PARALLEL RWY " + rwyEndName((int)rj, rwyDirs[rj]);
            return false;
        }
    }
    double tDecide = now + (kApproachDist - 1050) / (f.ac->vapp + 8.0);
    double busyUntil = now;
    for (auto& g : flights) {
        if (g.id == f.id || g.rwy < 0 || (g.rwy != ri && rwyRelation(ri, g.rwy) != 1)) continue;
        bool uses = g.ph == Phase::Approach || g.ph == Phase::Rollout || g.ph == Phase::LineUp || g.ph == Phase::Takeoff || rwyLock[g.rwy] == g.id;
        if (!uses) continue;
        busyUntil = std::max(busyUntil, g.tRwyFree);
        if (tDecide < g.tRwyFree + 15) {
            why = (g.rwy == ri ? "RUNWAY IS NEEDED BY " : "RUNWAY IS NEEDED (THE CROSSING RWY " + rwyEndName(g.rwy, rwyDirs[g.rwy]) + ") BY ") + g.call + " UNTIL " + hhmm(g.tRwyFree + 59);
            return false;
        }
    }
    // departures waiting at the runway get their gap between two landings
    for (auto& g : flights) {
        if (g.ph != Phase::HoldShort || g.rwy != ri || now - g.tPhase < 20) continue;
        busyUntil += (g.sLine - g.s) / (g.backtrack ? 9.0 : 5.0) + (g.backtrack ? 30 : 0) + 6 + g.ac->vapp * 1.05 / 2.0 + 14 + 36;
        if (tDecide < busyUntil + 15) { why = "GAP FOR DEPARTURE " + g.call + " AT THE RUNWAY"; return false; }
    }
    // ... and so does traffic waiting to cross it
    for (auto& g : flights)
        for (auto& x : g.xings) {
            if (x.rwy != ri || x.done || x.cleared || x.since <= 0 || now - x.since < 20) continue;
            busyUntil += 45;
            if (tDecide < busyUntil + 15) { why = "GAP FOR " + g.call + " TO CROSS THE RUNWAY"; return false; }
        }
    return true;
}

void Sim::updApproach(Flight& f, float h) {
    Vec2 T, d;
    float Lr;
    runwayGeom(f.rwy, f.rwyDir, T, d, Lr);
    LandingRoll lr = landingRoll(f.ac->vapp, Lr);
    float aim = lr.aim, fl = lr.td - lr.aim;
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
    snprintf(b, sizeof b, "ON FINAL RWY %s  %.1f KM  %d M  %d KT", rwyEndName(f.rwy, f.rwyDir).c_str(), std::max(0.0f, f.x) / 1000, (int)alt, (int)(f.v * 1.944f));
    f.status = b;
    if (!f.decided && alt <= 55) {
        // the decision: the runway must be free, otherwise full power and round again
        f.decided = true;
        std::string busy;
        if (!rwyBusy(f.rwy, f.id, &busy) && !rwyCross[f.rwy].empty())
            if (const Flight* c = flightById(rwyCross[f.rwy][0])) busy = c->call + " IS CROSSING THE RUNWAY";
        if (!busy.empty()) {
            f.ph = Phase::GoAround;
            f.tPhase = now;
            f.goArounds++;
            goArounds++;
            f.note = "WENT AROUND: " + busy;
            releaseAll(f);
            return;
        }
        rwyLock[f.rwy] = f.id;
    }
    if (f.x <= -fl) {
        f.ph = Phase::Rollout;
        f.pose.alt = 0;
        f.pose.roll = 0;
        f.v = std::min(f.v, lr.vtd);   // 5 kt lost in the flare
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
bool Sim::departPlan(const Flight& f, DepPlan& dp, int ri) const {
    int si = standIndex(f.stand);
    if (si < 0 || standNode[si] < 0) return false;
    if (ri < 0) {
        // The runway open for departures with the cheapest way out: the taxi route, every runway it
        // has to cross, the aircraft already queueing for it. One too short for the flight only
        // when there is nothing else.
        float bc = 1e30f;
        bool found = false;
        float need = f.rwyNeed > 0 ? f.rwyNeed : (f.ac ? f.ac->rwy : 0.0f);
        for (size_t r = 0; r < rwyUse.size(); r++) {
            if (!(rwyUse[r] & 2)) continue;
            DepPlan t;
            if (!departPlan(f, t, (int)r)) continue;
            float c = t.cost + 700.0f * (float)routeCrossings(t.best, (int)r) + 400.0f * (float)rwyQueue((int)r, false) +
                      (ap->runways[r].length() < need ? 1e6f : 0.0f);
            if (c < bc) { bc = c; dp = t; found = true; }
        }
        return found;
    }
    dp.rwy = ri;
    dp.dir = ri < (int)rwyDirs.size() ? rwyDirs[ri] : 0;
    const Stand& st = ap->stands[si];
    int sn = standNode[si];
    Vec2 T, d;
    float Lr;
    runwayGeom(ri, dp.dir, T, d, Lr);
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
int Sim::holdStep(const Flight& f, const std::vector<RouteStep>& r, const Flight& holder, int ri) const {
    DepPlan dp;
    if (ri < 0 || !departPlan(holder, dp)) return -1;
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
        if (e.len < L + 26.0f + (h == 0 ? ap->runways[ri].width * 0.5f + 35.0f : 22.0f)) bad = true;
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
    finishPath(f, w, &sv);
    for (auto& rs : f.route) rs.sEnd = f.cum[f.pmap[(int)rs.sEnd]];
    for (auto& ev : f.nodes) ev.s = f.cum[f.pmap[(int)ev.s]];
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
    findCrossings(f, true);
    (void)L;
    return true;
}

// Chooses where to enter the runway, how the tug pushes the aircraft back, and reserves the route.
bool Sim::planDeparture(Flight& f, bool commit) {
    int si = standIndex(f.stand);
    if (si < 0 || standNode[si] < 0) { setWait(f, "STAND HAS NO TAXI PATH"); return false; }
    bool anyDep = false;
    for (int u : rwyUse) if (u & 2) anyDep = true;
    if (!anyDep) { setWait(f, "NO RUNWAY IS OPEN FOR DEPARTURES (OPERATIONS > RUNWAYS)"); return false; }
    const Stand& st = ap->stands[si];
    int sn = standNode[si];
    float L = f.ac->L, w = 0.25f * L;
    DepPlan dp;
    if (!departPlan(f, dp)) { setWait(f, "NO TAXI ROUTE FROM STAND " + st.name + " TO A RUNWAY OPEN FOR DEPARTURES"); return false; }
    int ri = dp.rwy;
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
    {   // One push at a time where two pushes meet: two stands that push onto the same junction (facing
        // each other across a lane, or side by side) would each stop for the other's wings and lock the
        // lane. The ground controller clears the second when the first has moved off.
        std::vector<Vec2> way{nodes[sn].p};
        float want = L + 15, run = 0;
        int upto = altEdge >= 0 ? kStep : (int)best.size();
        for (int i = 0; i < upto && run < want; i++) {
            std::vector<Vec2> p = edges[best[i].edge].pts;
            if (!best[i].fwd) std::reverse(p.begin(), p.end());
            for (size_t k = 1; k < p.size() && run < want; k++) { run += dist(way.back(), p[k]); way.push_back(p[k]); }
        }
        if (altEdge >= 0) {
            way.push_back(nodes[nk].p);
            const Edge& e = edges[altEdge];
            Vec2 far = e.a == nk ? e.pts.back() : e.pts.front();
            way.push_back(nodes[nk].p + normalize(far - nodes[nk].p) * std::min(dist(far, nodes[nk].p), 0.6f * L + 12));
        }
        float mine = 0.5f * std::max(L, f.ac->span);
        auto near = [&](Vec2 q, float r) {
            for (size_t k = 0; k + 1 < way.size(); k++) if (distPointSeg(q, way[k], way[k + 1]) < r) return true;
            return way.size() == 1 && dist(q, way[0]) < r;
        };
        for (auto& g : flights) {
            if (g.id == f.id || (g.ph != Phase::Pushback && g.ph != Phase::StartUp)) continue;
            float r = mine + 0.5f * std::max(g.ac->L, g.ac->span) + 5;
            bool hit = near(g.pose.pos, r);
            if (!hit && g.ph == Phase::Pushback)
                for (float s = g.s; s <= g.sStop + 0.1f && !hit; s += 10) hit = near(pathPoint(g, std::min(s, g.sStop)), r);
            if (hit) {
                setWait(f, "PUSHBACK: WAITING FOR " + g.call + (g.ph == Phase::Pushback ? " TO FINISH ITS PUSHBACK" : " TO START ITS ENGINES AND TAXI AWAY"));
                return false;
            }
        }
        // the junctions the push puts it on (its nose, tail or wings over them): free, or no push -
        // else it would stand there with an aircraft that holds them waiting for it
        pushNodes.clear();
        for (size_t n = 0; n < nodes.size(); n++) {
            if ((int)n == sn || !junctionNode((int)n) || !near(nodes[n].p, mine + 10.0f)) continue;
            if (const Flight* o = junctionTaken((int)n, f)) {
                setWait(f, "PUSHBACK: WAITING FOR " + o->call + " TO PASS THE JUNCTION BEHIND");
                return false;
            }
            pushNodes.push_back((int)n);
        }
    }
    if (!commit) return true;
    for (int n : pushNodes) nodes[n].owner = f.id;   // until it has taxied off them (buildTaxiOut keeps those on its way)

    f.rwy = ri;
    f.rwyDir = dp.dir;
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
        f.sStop = f.cum[f.pmap[stopIdx]];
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
        f.sStop = f.cum[f.pmap[stopIdx]];
    }
    for (auto& rs : f.route) if (rs.sEnd < 1e8f) rs.sEnd = f.cum[f.pmap[(int)rs.sEnd]];
    for (auto& ev : f.nodes) ev.s = f.cum[f.pmap[(int)ev.s]];
    for (auto& v : f.segV) v = 2;
    f.s = w;
    f.v = 0;
    f.plan = "PUSHBACK > " + routeNames(f.route) + " > RWY " + rwyEndName(ri, dp.dir) + (bt ? " (BACKTRACK)" : "");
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
    f.reverse = false;   // (finishPath rounds the corners for forward taxiing)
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
    finishPath(f, w, &sv);
    for (int i = f.resumeStep; i < (int)f.route.size(); i++) f.route[i].sEnd = f.cum[f.pmap[(int)f.route[i].sEnd]];
    for (auto& e2 : ev) e2.s = f.cum[f.pmap[(int)e2.s]];
    // junctions it still holds from the push stay locked; the others are given back
    for (size_t n = 0; n < nodes.size(); n++) {
        if (nodes[n].owner != f.id) continue;
        bool keep = false;
        for (auto& e2 : ev) if (e2.node == (int)n) keep = true;
        if (!keep) nodes[n].owner = -1;
    }
    f.nodes = ev;
    f.routeIdx = std::min(f.resumeStep, (int)f.route.size());
    f.sExcl = f.cum[f.pmap[exclIdx]] + L * 0.5f;
    f.reverse = false;
    f.s = w;
    f.v = 0;
    f.sLine = f.cum[f.pmap[lineIdx]];
    f.sHold = std::max(f.s, f.cum[f.pmap[entryIdx]] - (rw.width * 0.5f + 45));
    f.sStop = f.sHold;
    placeOnPath(f);
    findCrossings(f, false);
    for (auto& x : f.xings) f.plan += " (CROSSES RWY " + rwyEndName(x.rwy, rwyDirs[x.rwy]) + ")";
}

void Sim::updGround(Flight& f, float h) {
    const AircraftInfo* ac = f.ac;
    float L = ac->L;
    float taxiV = ac->code >= 'D' ? 10.0f : 12.0f;
    int si = standIndex(f.stand);
    const Stand* st = si >= 0 ? &ap->stands[si] : nullptr;
    switch (f.ph) {
        case Phase::Rollout: {
            // the first 10 s: nose down, spoilers up, reversers out, 10 kt lost; then the wheel brakes.
            // follow() plans at 0.8 x its brake figure, so 1.25 x rollDecel brakes at rollDecel.
            bool trans = f.s - 0.25f * L < f.rollTrans;
            float cap = std::max(14.0f, f.v - (trans ? 0.52f : f.rollDecel) * h);
            follow(f, h, cap, f.rollDecel * 1.25f);
            f.pose.pitch = towards(f.pose.pitch, 0, 2.5f * h);
            f.pose.spoilers = towards(f.pose.spoilers, 1, 2.0f * h);
            f.pose.reversers = towards(f.pose.reversers, f.v > 32 ? 1.0f : 0.0f, 0.8f * h);
            f.status = trans ? "TOUCHDOWN - SPOILERS UP, REVERSE THRUST"
                     : f.pose.reversers > 0.5f ? "LANDED - REVERSE THRUST AND BRAKES" : "LANDED - BRAKING";
            if (f.v <= 15.5f) f.ph = Phase::TaxiIn;
            break;
        }
        case Phase::TaxiIn: {
            if (f.gHold >= 0) groundHold(f, (int)now != (int)(now - h));
            // still on the runway after landing: it keeps braking as planned down to the turn-off speed
            bool landed = f.rwy >= 0 && rwyLock[f.rwy] == f.id && f.rollTrans > 0 && !f.backtrack;
            follow(f, h, 15.0f, landed ? std::max(1.1f, f.rollDecel * 1.25f) : 1.1f);
            f.pose.spoilers = towards(f.pose.spoilers, 0, 1.0f * h);
            f.pose.reversers = towards(f.pose.reversers, 0, 0.8f * h);
            f.pose.flaps = towards(f.pose.flaps, 0, 0.06f * h);
            f.pose.pitch = 0;
            if (f.rwy >= 0 && rwyLock[f.rwy] == f.id) {
                const Runway& r = ap->runways[f.rwy];
                if (distPointSeg(f.pose.pos, r.a, r.b) > r.width * 0.5f + 30) rwyLock[f.rwy] = -1;
                else f.status = f.backtrack ? "BACKTRACKING ON THE RUNWAY TO THE EXIT" : "VACATING RWY " + rwyEndName(f.rwy, f.rwyDir);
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
            f.status = "TAXI TO RWY " + rwyEndName(f.rwy, f.rwyDir);
            if (f.s >= f.sHold - 0.5f && f.v < 0.1f) { f.ph = Phase::HoldShort; f.tPhase = now; }
            break;
        }
        case Phase::HoldShort: {
            f.status = "HOLDING SHORT OF RWY " + rwyEndName(f.rwy, f.rwyDir);
            f.pose.flaps = towards(f.pose.flaps, 0.4f, 0.05f * h);
            yieldBeyond(f, f.sHold + L * 0.5f + 4.0f);
            int holder = rwyLock[f.rwy];
            if (holder >= 0 && holder != f.id && !flightById(holder)) rwyLock[f.rwy] = -1;
            std::string busy;
            if (rwyBusy(f.rwy, f.id, &busy)) { setWait(f, busy); break; }
            // nobody crossing it, and traffic that has waited long to cross goes first
            if (!rwyCross[f.rwy].empty()) {
                const Flight* c = flightById(rwyCross[f.rwy][0]);
                setWait(f, "TRAFFIC CROSSING THE RUNWAY: " + (c ? c->call : std::string("?")));
                break;
            }
            const Flight* crosser = nullptr;
            for (auto& o : flights)
                for (auto& x : o.xings)
                    if (x.rwy == f.rwy && !x.done && !x.cleared && x.since > 0 && now - x.since > 45) crosser = &o;
            if (crosser) { setWait(f, "LETTING " + crosser->call + " CROSS THE RUNWAY FIRST"); break; }
            // enough time to line up and go before the next landing (here or on a runway that crosses it)?
            double occ = (f.sLine - f.s) / (f.backtrack ? 9.0 : 5.0) + (f.backtrack ? 30 : 0) + 6 + f.ac->vapp * 1.05 / 2.0 + 14;
            double need = occ + 36;
            const Flight* lander = nullptr;
            for (auto& o : flights)
                if (o.ph == Phase::Approach && o.rwy >= 0 && (o.rwy == f.rwy || rwyRelation(f.rwy, o.rwy) == 1) && etaThreshold(o) < need) { lander = &o; break; }
            if (lander) { setWait(f, "LANDING TRAFFIC ON FINAL: " + lander->call); break; }
            // wake turbulence behind the previous take-off, here or on a close parallel runway
            {
                int cat = wakeCat(f.ac);
                double lineup = (f.sLine - f.s) / (f.backtrack ? 9.0 : 5.0) + (f.backtrack ? 30 : 0) + 6;
                std::string sep;
                for (size_t rj = 0; rj < rwyLastDep.size() && sep.empty(); rj++) {
                    if ((int)rj != f.rwy && rwyRelation(f.rwy, (int)rj) != 2) continue;
                    int gap = departureSpacing(rwyLastDepCat[rj], cat);
                    double left = gap - (now - rwyLastDep[rj]) - lineup;
                    if (left > 0)
                        sep = gap > 60 ? std::string("WAKE TURBULENCE: ") + TextFormat("%d S", gap) + " BEHIND A " + wakeName(rwyLastDepCat[rj]) + " DEPARTURE"
                                       : "DEPARTURE SPACING: 1 MINUTE BEHIND THE PREVIOUS TAKE-OFF";
                }
                if (!sep.empty()) { setWait(f, sep); break; }
            }
            // every junction from here to where it lines up must be free before it takes the runway
            {
                const Flight* in = nullptr;
                for (auto& ev : f.nodes) if (!in && !ev.passed && !ev.locked && ev.s > f.s) in = junctionTaken(ev.node, f);
                if (in && now - f.tPhase < 900) { setWait(f, "THE WAY ONTO THE RUNWAY IS TAKEN BY " + in->call); break; }
            }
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
                    rwyLastDep[f.rwy] = now;
                    rwyLastDepCat[f.rwy] = wakeCat(f.ac);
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

std::string Sim::flyAway(int id) {
    Flight* f = nullptr;
    for (auto& g : flights) if (g.id == id) f = &g;
    if (!f || f->lifted || f->ph >= Phase::Climb) return "THAT AIRCRAFT IS ON ITS WAY ALREADY";
    const bool ground = onGround(*f);
    // a perfect visit: everybody came along, nobody was left behind, on time
    if (!f->paid) {
        missedPax = std::max(0, missedPax - f->paxMissed);
        f->paxMissed = f->paxNoShow = 0;
        if (f->paxDep > 0) f->paxOut = f->paxDep;
        f->brd = (float)f->paxOut;
        f->deb = (float)f->paxIn;
        if (!f->doorsClosed) today().pax += f->paxIn + f->paxOut;
        if (int si = standIndex(f->stand); si < 0 || (f->offer >= 0 && ap->stands[si].cls() > offers[f->offer].want)) f->stand = -1;   // (no worse stand either)
        double sta = f->sta, sdt = f->sdt, park = f->tPark, sdt0 = f->sdt0;
        f->sdt = f->sdt0 = now;
        f->tPark = now - (sdt - sta);
        settle(*f);
        handled++;
        f->paid = true;
        f->sdt = sdt;
        f->sdt0 = sdt0;
        f->tPark = park;
    }
    paxFlyAway(f->id);
    f->eachVehicle([&](int& v) { if (v >= 0) releaseVeh(v); });
    f->busTrips.clear();
    f->more.clear();
    releaseAll(*f);
    for (int& l : rwyLock) if (l == f->id) l = -1;
    killStreams(f->id);
    f->streamGate = f->streamBrd = f->streamDeb = -1;
    f->termStreams.clear();
    f->ramp = f->cleanTeam = f->brdOpen = f->gateOpen = f->busBoard = false;
    f->doorsClosed = true;
    f->desks.clear();
    f->stand = -1;
    f->gateItem = f->gateTerm = -1;
    f->rwy = -1;
    f->gHold = -1;
    f->wait.clear();
    f->note = "TAKEN OUT OF THE GAME: ITS VISIT COUNTS AS A PERFECT ONE";
    f->lifted = true;
    f->tPhase = now;
    f->ph = ground ? Phase::Climb : Phase::Done;
    f->status = "FLIES AWAY";
    if (ground) f->v = 45;
    return f->call + " FLIES AWAY. ITS VISIT COUNTS AS A PERFECT ONE: ON TIME, EVERYBODY ABOARD, PAID IN FULL";
}

void Sim::updTakeoff(Flight& f, float h) {
    if (f.lifted || f.rwy < 0) {   // straight up and away from where it stood (flyAway)
        Vec2 d = {cosf(f.pose.rot), sinf(f.pose.rot)};
        f.v = towards(f.v, 95, 4.0f * h);
        f.pose.pos += d * (f.v * h);
        f.pose.alt += f.v * 0.30f * h;
        f.pose.pitch = towards(f.pose.pitch, 14, 10 * h);
        f.pose.gear = f.pose.alt < 30;
        f.status = "FLIES AWAY";
        if (now - f.tPhase > 60) { f.ph = Phase::Done; f.tPhase = now; }
        return;
    }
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
    paxSync();
    double simDt = std::min(realDt, 0.1f) * speed();
    int n = std::max(1, std::min(400, (int)std::ceil(simDt / 0.2)));
    float h = (float)(simDt / n);
    // From x120 on only as much as fits into a frame: the picture stays smooth, and realSpeed says how fast it goes.
    const auto began = std::chrono::steady_clock::now();
    const double from = now;
    const bool limited = speedIdx > 4;
    // the passengers move once a frame, or once a simulated second when time runs fast
    double paxStep = std::min(1.0, simDt) - 1e-6;
    for (int i = 0; i < n; i++) {
        step(h);
        paxAcc += h;
        bool stop = limited && std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count() > 0.024;
        if (paxAcc >= paxStep || i == n - 1 || stop) { paxUpdate((float)paxAcc); paxAcc = 0; }
        if (stop) break;
    }
    if (realDt > 1e-4f) {
        float r = (float)((now - from) / realDt);
        realSpeed = realSpeed <= 0 ? r : realSpeed + (r - realSpeed) * std::min(1.0f, realDt * 2);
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
    if (opened && now - lastGA > 120) { lastGA = now; spawnGA(); }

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
    if (tick && (int)now % 30 == 0) breakLocks();
    if (tick)   // crossings of flights that are gone or were planned again
        for (size_t ri = 0; ri < rwyCross.size(); ri++)
            rwyCross[ri].erase(std::remove_if(rwyCross[ri].begin(), rwyCross[ri].end(), [&](int id) {
                const Flight* g = flightById(id);
                if (!g) return true;
                for (auto& x : g->xings) if (x.rwy == (int)ri && x.cleared && !x.done) return false;
                return true;
            }), rwyCross[ri].end());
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

// sim_pax.cpp - every passenger inside the terminals.
// A departing passenger comes in at an entrance, checks in (desk of the flight, self check-in or
// not at all), takes the shortest way to the gate - whatever checkpoints lie on that way are passed
// by standing in their line - sits down near the gate, and when the gate opens lines up at the gate
// desk. An arriving passenger steps in at the gate, waits at the baggage belt and leaves through an
// entrance door. Where to walk comes from the navigation grid (termnav.h); nothing here knows the
// layout of a terminal.
#include "sim.h"
#include "termnav.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace {

unsigned hashU(unsigned x) {
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
float hash01(unsigned x) { return (hashU(x) & 0xffffff) / 16777216.0f; }
Vec2 dirOf(float r) { return {cosf(r), sinf(r)}; }

// what a passenger is doing
enum { S_PENDING, S_GO, S_PATH, S_QUEUE, S_SERVE, S_WAIT, S_LINK, S_SEATED, S_STANDING, S_BELT, S_STUCK, S_RIDE };
// what the passenger wants next
enum { G_CHECKIN, G_BAGDROP, G_LOUNGE, G_BOARD, G_BELT, G_EXIT };
// what is at the end of the field being followed
enum { AR_PORTAL, AR_QUEUE, AR_LOUNGE, AR_BELT, AR_DOOR, AR_CONN };
// what happens at the end of a short walk or a wait
enum { AF_NEXT, AF_RESUME, AF_SERVE, AF_ASIDE, AF_ASIDE2, AF_SIT, AF_STAND, AF_BELT, AF_REMOVE, AF_GATE };

const float kSkin = 0.08f;        // people stand this much above the floor slab
const double kBreachFine = 10;    // per passenger who boards unscreened

}  // namespace

struct Pax {
    bool alive = false;
    int flight = -1;
    bool dep = true, intl = false;
    short term = 0, floor = 0;
    Vec2 pos;
    float rot = 0, h = 0, speed = 1.3f, side = 0, dist = 0, moved = 0, delay = 0;
    unsigned seed = 0;
    unsigned char st = S_PENDING, goal = G_LOUNGE, arr = 0, after = 0, goalArr = 0;
    int field = -1, goalField = -1;
    int portal = -1, queue = -1, svc = -1, lastSvc = -1, hq = -1, tq = -1;
    float qs = 0;
    double t0 = 0, t1 = 0, stuckSince = -1;
    int why = -1;                // stuck: why there is no way and what to build (PaxWorld::whys)
    Vec2 wp;
    bool hasWp = false;
    std::vector<Vec2> path;
    int pi = 0;
    int seat = -1, belt = -1, slot = -1, door = -1, bside = 0;
    bool screened = false, stamped = false, bags = false, extra = false, egate = false, kiosk = false;
    bool walking = false, seated = false, hidden = false, doorWalk = false, missed = false;
    Vec2 la, lb;                 // on a link: from, to (and riding to another terminal: where they come out there)
    float lh0 = 0, lh1 = 0;
    int lkind = 0, lfloor = 0;
    // to another terminal: the connector here, the one there (TermNav::conns) and that terminal
    int connAt = -1, connTo = -1;
    short dest = -1;
    // for the passenger's story (click a passenger)
    double tIn = 0, tJoin = 0;   // came into the building, joined the line
    float waited = 0;            // seconds spent in lines so far
    bool checked = false, online = false;
};

struct PaxWorld {
    struct QRt {
        std::vector<int> line;       // passengers, the first is next
        int heading = 0;             // passengers on their way to this line
        std::vector<int> flights;    // check-in: the flights it takes
        // how long people waited here: this hour [0] and the hour before [1]
        int hour = -1, served[2] = {0, 0};
        float waitSum[2] = {0, 0}, waitMax[2] = {0, 0};
        void age(int h) {
            if (hour == h) return;
            bool next = hour == h - 1;
            served[1] = next ? served[0] : 0; waitSum[1] = next ? waitSum[0] : 0; waitMax[1] = next ? waitMax[0] : 0;
            served[0] = 0; waitSum[0] = waitMax[0] = 0;
            hour = h;
        }
    };
    struct TermRt {
        int id = 0;                  // the terminal's id (PolyArea::id): it outlives an edit, the index may not
        const PolyArea* poly = nullptr;
        TermNav* nav = nullptr;
        std::vector<QRt> q;
        std::vector<int> busy;       // per service: the passenger there, -1 = free
        std::vector<char> staffed;
        std::vector<int> seatBy;
        std::vector<std::vector<int>> gateSeats, gateQueues;
        std::vector<char> gateStaff;
        std::vector<std::vector<int>> beltUse;
        std::vector<int> beltField;  // two per belt: one for each long side
        std::vector<float> pen, penNoE;
        std::vector<int> ciQueues, kioskQueues, dropQueues;
    };
    std::vector<TermRt> terms;
    std::vector<Pax> pax;
    std::vector<int> freeIdx;
    float rent = 0;
    float shopArea = 0;                  // square metres of rooms with a tenant
    // why passengers found no way, and what to build: worked out once per start region and target
    std::vector<std::string> whys;
    std::map<long long, int> whyIx;
};

struct PaxOps {
    Sim& S;
    PaxWorld& W;
    typedef PaxWorld::TermRt TermRt;

    Flight* flight(int id) {
        for (auto& f : S.flights) if (f.id == id) return &f;
        return nullptr;
    }
    static int staffRoleOf(const NavService& sv) {
        return sv.kind == SV_GATEDESK ? SR_GATE : sv.staffRole == NS_SECURITY ? SR_SECURITY : sv.staffRole == NS_POLICE ? SR_POLICE : SR_CHECKIN;
    }
    static int gateIndex(const TermRt& T, int item) {
        for (size_t i = 0; i < T.nav->gates.size(); i++) if (T.nav->gates[i].item == item) return (int)i;
        return -1;
    }
    static int queueField(TermRt& T, int qi) {
        NavQueue& Q = T.nav->queues[qi];
        if (Q.field < 0) Q.field = T.nav->field(Q.floor, Q.join);
        return Q.field;
    }
    // Metres worth of waiting in a line right now (what it adds to the length of a way).
    static float queueWait(const TermRt& T, int qi) {
        const NavQueue& Q = T.nav->queues[qi];
        float cyc = svcTime(Q.kind) + 3.5f + (Q.kind == SV_SECURITY ? 0.0f : 0.1f * svcExtra(Q.kind));
        return (float)(T.q[qi].line.size() + T.q[qi].heading) * cyc / (float)std::max<size_t>(1, Q.services.size()) * 1.3f;
    }

    // ------------------------------------------------------------ set-up

    void reset() {
        W.terms.clear();
        W.pax.clear();
        W.freeIdx.clear();
        W.whys.clear();
        W.whyIx.clear();
        W.rent = 0;
        W.shopArea = 0;
        for (auto& t : S.ap->terminals) {
            TermRt T;
            T.id = t.id;
            T.poly = &t;
            T.nav = &navFor(t);
            TermNav& nav = *T.nav;
            T.q.resize(nav.queues.size());
            T.busy.assign(nav.services.size(), -1);
            T.staffed.assign(nav.services.size(), 0);
            T.seatBy.assign(nav.seats.size(), -1);
            T.pen.assign(nav.portals.size(), 0);
            T.penNoE.assign(nav.portals.size(), 0);
            T.gateStaff.assign(nav.gates.size(), 0);
            // the seats around each gate, nearest first
            std::vector<int> seatReg(nav.seats.size());
            for (size_t i = 0; i < nav.seats.size(); i++)
                seatReg[i] = nav.regionAt(nav.seats[i].floor, nav.freeNear(nav.seats[i].floor, nav.seats[i].pos, 3));
            T.gateSeats.resize(nav.gates.size());
            T.gateQueues.resize(nav.gates.size());
            for (size_t gi = 0; gi < nav.gates.size(); gi++) {
                const NavGate& g = nav.gates[gi];
                int reg = nav.regionAt(g.floor, g.lounge);
                std::vector<std::pair<float, int>> c;
                for (size_t i = 0; i < nav.seats.size(); i++) {
                    if (nav.seats[i].floor != g.floor || seatReg[i] != reg || reg < 0) continue;
                    float d = dist(nav.seats[i].pos, g.lounge);
                    if (d < 75) c.push_back({d, (int)i});
                }
                std::sort(c.begin(), c.end());
                for (auto& e : c) T.gateSeats[gi].push_back(e.second);
                for (size_t qi = 0; qi < nav.queues.size(); qi++) {
                    const NavQueue& Q = nav.queues[qi];
                    if (Q.kind == SV_GATEDESK && !Q.services.empty() && nav.services[Q.services[0]].gate == g.item) T.gateQueues[gi].push_back((int)qi);
                }
            }
            for (size_t qi = 0; qi < nav.queues.size(); qi++) {
                int k = nav.queues[qi].kind;
                if (nav.queues[qi].services.empty()) continue;
                if (k == SV_CHECKIN) T.ciQueues.push_back((int)qi);
                else if (k == SV_KIOSK) T.kioskQueues.push_back((int)qi);
                else if (k == SV_BAGDROP) T.dropQueues.push_back((int)qi);
            }
            for (auto& b : nav.belts) {
                T.beltUse.push_back(std::vector<int>(b.slots.size(), 0));
                size_t n = b.slots.size();
                for (int sd = 0; sd < 2; sd++)
                    T.beltField.push_back(n >= 2 ? nav.field(b.floor, nav.freeNear(b.floor, b.slots[sd * (n / 2) + n / 4], 4)) : -1);
            }
            for (auto& r : nav.rooms)
                if (r.closed && r.doors > 0 && r.problem.empty()) {
                    W.rent += roomRent(r.type) * r.area;
                    if (roomRent(r.type) > 0) W.shopArea += r.area;
                }
            W.terms.push_back(std::move(T));
        }
    }

    // The terminals were edited while the airport runs. Every line, desk, seat and belt is new, so
    // nobody can keep a place in them: everybody stays with what they have done so far (checked in,
    // screened, stamped), steps to the nearest place they can stand in the new layout and decides
    // again where to go. Who was in a terminal that is gone is gone with it.
    void rehome() {
        std::vector<int> oldIds;
        for (auto& T : W.terms) oldIds.push_back(T.id);
        std::vector<Pax> old;
        old.swap(W.pax);
        reset();
        auto newIndex = [&](int t) {
            if (t < 0 || t >= (int)oldIds.size()) return -1;
            for (size_t k = 0; k < W.terms.size(); k++) if (W.terms[k].id == oldIds[t]) return (int)k;
            return -1;
        };
        for (auto& f : S.flights) {
            f.gateTerm = newIndex(f.gateTerm);
            f.landTerm = newIndex(f.landTerm);
            if (f.gateTerm < 0) f.gateItem = f.arrGate = -1;
            f.desks.clear();
            bool gone = f.ph == Phase::Done || f.ph == Phase::Cancelled;
            if (!gone && f.ph <= Phase::PushWait) S.paxGate(f);
            int lt = f.landTerm;   // the belts are in the landside terminal
            if (lt < 0 || f.belt >= (int)W.terms[lt].nav->belts.size() || f.belt == -2) f.belt = -1;   // chosen again
            if (f.ciOpen && !f.ciDone) assignDesks(f);
        }
        for (auto& o : old) {
            if (!o.alive) continue;
            Flight* f = flight(o.flight);
            int nt = newIndex(o.term);
            if (o.st == S_RIDE) nt = newIndex(o.dest);   // riding over: they arrive
            if (o.st == S_PENDING && f && f->landTerm >= 0) nt = f->landTerm;   // not here yet: they come to the flight's terminal
            TermNav* nav = nt >= 0 ? W.terms[nt].nav : nullptr;
            if (!nav || nav->floors.empty()) {
                if (o.dep && f && !o.missed) { f->paxMissed++; S.missedPax++; }
                continue;
            }
            Pax a = o;
            a.term = (short)nt;
            a.why = -1;
            a.stuckSince = -1;
            int lt = f && f->landTerm >= 0 ? f->landTerm : nt;   // the belt is in the landside terminal
            if (a.belt >= (int)W.terms[lt].nav->belts.size()) a.belt = -1;
            if (a.st == S_PENDING) { add(a); continue; }
            if (a.st == S_LINK || a.st == S_RIDE) { a.floor = (short)a.lfloor; a.pos = a.lb; }
            a.connAt = a.connTo = -1;
            a.dest = -1;
            a.floor = (short)std::max(0, std::min((int)a.floor, (int)nav->floors.size() - 1));
            a.pos = nav->freeNear(a.floor, a.pos, 40);
            a.field = a.goalField = a.portal = a.queue = a.svc = a.hq = a.tq = -1;
            a.seat = a.slot = a.door = -1;
            a.path.clear();
            a.pi = 0;
            a.hasWp = a.seated = a.hidden = a.doorWalk = false;
            a.st = S_GO;
            next(add(a));
        }
    }

    int add(const Pax& a) {
        int i;
        if (!W.freeIdx.empty()) { i = W.freeIdx.back(); W.freeIdx.pop_back(); W.pax[i] = a; }
        else { i = (int)W.pax.size(); W.pax.push_back(a); }
        W.pax[i].alive = true;
        return i;
    }

    void setHead(Pax& a, int q) {
        TermRt& T = W.terms[a.term];
        if (a.hq >= 0) T.q[a.hq].heading--;
        a.hq = q;
        if (q >= 0) T.q[q].heading++;
    }

    // Lets go of everything the passenger holds: seat, place in a line, desk position, belt place.
    void detach(int i) {
        Pax& a = W.pax[i];
        TermRt& T = W.terms[a.term];
        setHead(a, -1);
        if (a.seat >= 0) { if (T.seatBy[a.seat] == i) T.seatBy[a.seat] = -1; a.seat = -1; }
        if (a.st == S_QUEUE && a.queue >= 0) {
            auto& ln = T.q[a.queue].line;
            ln.erase(std::remove(ln.begin(), ln.end(), i), ln.end());
        }
        if (a.svc >= 0) { if (T.busy[a.svc] == i) T.busy[a.svc] = -1; a.svc = -1; }
        if (a.slot >= 0 && a.belt >= 0) { T.beltUse[a.belt][a.slot]--; a.slot = -1; }
        a.seated = false;
        a.queue = -1;
        a.tq = -1;
    }

    void remove(int i) {
        detach(i);
        W.pax[i].alive = false;
        W.pax[i].path.clear();
        W.freeIdx.push_back(i);
    }

    // ------------------------------------------------------------ finding the way

    // tf = the field the passenger could not follow (-1 = there was nothing to follow); why = a reason given instead
    void stuck(Pax& a, int tf = -1, const char* why = nullptr) {
        setHead(a, -1);
        a.st = S_STUCK;
        a.t1 = S.now + 6;
        if (a.stuckSince < 0) a.stuckSince = S.now;
        TermNav& nav = *W.terms[a.term].nav;
        std::string w;
        if (!why && tf >= 0) {   // worked out once for each start region and target
            int r0 = nav.regionAt(a.floor, nav.freeNear(a.floor, a.pos, 4));
            long long key = ((long long)a.term << 40) | ((long long)(r0 + 1) << 20) | (long long)(tf + 1);
            auto it = W.whyIx.find(key);
            if (it != W.whyIx.end()) { a.why = it->second; return; }
            w = nav.whyNoRoute(a.floor, a.pos, tf);
            a.why = W.whyIx[key] = whyIndex(w);
            return;
        }
        a.why = whyIndex(why ? why : "THERE IS NOWHERE TO GO");
    }
    int whyIndex(const std::string& w) {
        for (size_t i = 0; i < W.whys.size(); i++) if (W.whys[i] == w) return (int)i;
        W.whys.push_back(w);
        return (int)W.whys.size() - 1;
    }

    // Sets the passenger off towards the target of a field: straight there, or first to the
    // checkpoint or stairs the cheapest way leads through.
    void route(Pax& a, int tf, int arr) {
        TermRt& T = W.terms[a.term];
        TermNav& nav = *T.nav;
        a.goalField = tf;
        a.goalArr = (unsigned char)arr;
        if (nav.regionAt(a.floor, nav.freeNear(a.floor, a.pos, 4)) < 0) {
            // stood at the end of a line so long that it ran out of the building: squeeze back in
            Vec2 back = nav.freeNear(a.floor, a.pos, 80);
            if (nav.regionAt(a.floor, back) >= 0) { a.pos = back; a.hasWp = false; }
        }
        int first = -1;
        float c = tf >= 0 ? nav.route(a.floor, a.pos, tf, a.egate ? T.pen : T.penNoE, first) : 1e9f;
        if (c >= 1e8f) { stuck(a, tf); return; }
        a.stuckSince = -1;
        a.why = -1;
        if (first >= 0) {
            a.portal = first;
            a.field = nav.portalField(first);
            a.arr = AR_PORTAL;
            setHead(a, nav.portals[first].queue);
        } else {
            a.portal = -1;
            a.field = tf;
            a.arr = (unsigned char)arr;
            setHead(a, arr == AR_QUEUE ? a.tq : -1);
        }
        a.st = S_GO;
        a.hasWp = false;
    }

    float costTo(Pax& a, int tf) {
        TermRt& T = W.terms[a.term];
        int first;
        return tf >= 0 ? T.nav->route(a.floor, a.pos, tf, a.egate ? T.pen : T.penNoE, first) : 1e9f;
    }

    // ------------------------------------------------------------ between terminals

    // The terminal with an entrance that the passengers of terminal ti come in and go out through:
    // ti itself, or (a satellite) the nearest one an airside connector joins it to. -1 = none.
    static int landOf(const PaxWorld& W, int ti) {
        if (ti < 0 || ti >= (int)W.terms.size()) return -1;
        if (!W.terms[ti].nav->doors.empty()) return ti;
        int best = -1;
        float bd = 1e9f;
        for (auto& c : W.terms[ti].nav->conns)
            for (size_t tj = 0; tj < W.terms.size(); tj++) {
                if ((int)tj == ti || W.terms[tj].nav->doors.empty()) continue;
                for (auto& o : W.terms[tj].nav->conns)
                    if (o.zone == c.zone && dist(o.at, c.at) < bd) { bd = dist(o.at, c.at); best = (int)tj; }
            }
        return best;
    }
    // The terminal the passenger has to be in for what they want next.
    int needTerm(const Pax& a, const Flight* f) {
        if (f) {
            if (a.goal == G_CHECKIN || a.goal == G_BAGDROP || a.goal == G_BELT) return f->landTerm >= 0 ? f->landTerm : a.term;
            if (a.goal == G_LOUNGE || a.goal == G_BOARD) return f->gateTerm >= 0 ? f->gateTerm : a.term;
        }
        if (!W.terms[a.term].nav->doors.empty()) return a.term;   // out: through a door of this one
        int l = f && f->landTerm >= 0 ? f->landTerm : landOf(W, a.term);
        return l >= 0 ? l : a.term;
    }
    // Sets off to another terminal: to the connector here that gets them there soonest (the walk
    // to it and the ride). False = no connector joins the two.
    bool toTerm(int i, int to) {
        Pax& a = W.pax[i];
        TermNav& nav = *W.terms[a.term].nav;
        const TermNav& dn = *W.terms[to].nav;
        int bestA = -1, bestB = -1;
        float bc = 1e8f;
        for (size_t ca = 0; ca < nav.conns.size(); ca++) {
            float walk = -1;
            for (size_t cb = 0; cb < dn.conns.size(); cb++) {
                if (dn.conns[cb].zone != nav.conns[ca].zone) continue;
                if (walk < 0) walk = costTo(a, nav.field(nav.conns[ca].floor, nav.conns[ca].at));
                float c = walk + connectorSecs(dist(nav.conns[ca].at, dn.conns[cb].at)) * 1.35f;
                if (c < bc) { bc = c; bestA = (int)ca; bestB = (int)cb; }
            }
        }
        if (bestA < 0) return false;
        a.connAt = bestA;
        a.connTo = bestB;
        a.dest = (short)to;
        route(a, nav.field(nav.conns[bestA].floor, nav.conns[bestA].at), AR_CONN);
        return true;
    }
    // At the connector: in, and out again in the other terminal after the ride.
    void ride(int i) {
        Pax& a = W.pax[i];
        const TermNav& nav = *W.terms[a.term].nav;
        if (a.dest < 0 || a.dest >= (int)W.terms.size() || a.connAt < 0 || a.connAt >= (int)nav.conns.size() ||
            a.connTo < 0 || a.connTo >= (int)W.terms[a.dest].nav->conns.size()) { next(i); return; }
        const NavConn& here = nav.conns[a.connAt];
        const NavConn& there = W.terms[a.dest].nav->conns[a.connTo];
        setHead(a, -1);
        a.la = a.pos;
        a.lb = there.at;
        a.lfloor = there.floor;
        a.t0 = S.now;
        a.t1 = S.now + connectorSecs(dist(here.at, there.at));
        a.hidden = true;
        a.st = S_RIDE;
    }
    void rideEnd(int i) {
        Pax& a = W.pax[i];
        a.term = a.dest;
        a.floor = (short)a.lfloor;
        a.pos = a.lb;
        a.hidden = false;
        a.hasWp = false;
        a.connAt = a.connTo = -1;
        a.dest = -1;
        a.st = S_GO;
        next(i);
    }

    // Decides the next leg from what the passenger wants.
    void next(int i) {
        Pax& a = W.pax[i];
        TermRt& T = W.terms[a.term];
        TermNav& nav = *T.nav;
        Flight* f = flight(a.flight);
        setHead(a, -1);
        a.tq = -1;
        a.doorWalk = false;
        if (a.dep && a.goal != G_EXIT && (!f || f->ph == Phase::Cancelled || f->gateItem < 0 || f->gateTerm < 0)) a.goal = G_EXIT;
        for (int guard = 0; guard < 4; guard++) {
            // what they want is in another terminal (a satellite, or the main one from there): the
            // airside connector first
            int need = needTerm(a, f);
            if (need != a.term) {
                if (toTerm(i, need)) return;
                std::string w = "WHAT THEY NEED IS IN " + W.terms[need].poly->name + " AND NO AIRSIDE CONNECTOR JOINS IT TO " + T.poly->name +
                                ". DO THIS: PUT AN AIRSIDE CONNECTOR INTO BOTH TERMINALS, IN THE SAME KIND OF ZONE (SECURED OR INTERNATIONAL)";
                stuck(a, -1, w.c_str());
                return;
            }
            switch (a.goal) {
                case G_CHECKIN:
                case G_BAGDROP:
                case G_BOARD: {
                    const std::vector<int>* cand = nullptr;
                    if (a.goal == G_CHECKIN) cand = a.kiosk ? &T.kioskQueues : &f->desks;
                    else if (a.goal == G_BAGDROP) cand = &T.dropQueues;
                    else {
                        int gi = gateIndex(T, f->gateItem);
                        if (gi >= 0) cand = &T.gateQueues[gi];
                    }
                    int best = -1;
                    float bc = 1e8f;
                    if (cand)
                        for (int qi : *cand) {   // the line that is reached and passed soonest
                            float c = costTo(a, queueField(T, qi)) + queueWait(T, qi);
                            if (c < bc) { bc = c; best = qi; }
                        }
                    if (best < 0) {
                        if (a.goal == G_BOARD) { stuck(a, -1, "THE GATE HAS NO GATE DESK THAT IS REACHED. DO THIS: PUT A GATE DESK IN FRONT OF THE GATE, ON THE SAME SIDE OF EVERY WALL"); return; }
                        a.goal = G_LOUNGE;
                        continue;
                    }
                    a.tq = best;
                    route(a, queueField(T, best), AR_QUEUE);
                    return;
                }
                case G_LOUNGE: {
                    int gi = gateIndex(T, f->gateItem);
                    if (gi < 0) { stuck(a, -1, "THE FLIGHT'S GATE IS NOT IN THIS TERMINAL"); return; }
                    route(a, nav.field(nav.gates[gi].floor, nav.gates[gi].lounge), AR_LOUNGE);
                    return;
                }
                case G_BELT: {
                    if (a.belt < 0 || a.belt >= (int)nav.belts.size()) { a.goal = G_EXIT; continue; }
                    float c0 = costTo(a, T.beltField[a.belt * 2]), c1 = costTo(a, T.beltField[a.belt * 2 + 1]);
                    if (std::min(c0, c1) >= 1e8f) { a.goal = G_EXIT; continue; }
                    a.bside = c1 < c0 ? 1 : 0;
                    route(a, T.beltField[a.belt * 2 + a.bside], AR_BELT);
                    return;
                }
                default: {
                    int best = -1;
                    float bc = 1e8f;
                    for (size_t di = 0; di < nav.doors.size(); di++) {
                        float c = costTo(a, nav.field(nav.doors[di].floor, nav.doors[di].inside));
                        if (c < bc) { bc = c; best = (int)di; }
                    }
                    if (best < 0) {
                        // no door is reached: the reason for the nearest one
                        stuck(a, nav.doors.empty() ? -1 : nav.field(nav.doors[0].floor, nav.doors[0].inside),
                              nav.doors.empty() ? "THE TERMINAL HAS NO ENTRANCE DOOR TO LEAVE BY. DO THIS: PUT AN ENTRANCE DOOR INTO THE OUTER WALL OF THE FREE ZONE" : nullptr);
                        return;
                    }
                    a.door = best;
                    route(a, nav.field(nav.doors[best].floor, nav.doors[best].inside), AR_DOOR);
                    return;
                }
            }
        }
        stuck(a);
    }

    bool walkField(Pax& a, TermRt& T, float& budget) {
        TermNav& nav = *T.nav;
        Vec2 tg = nav.fieldTarget(a.field);
        for (int it = 0; it < 8; it++) {
            if (dist(a.pos, tg) < 0.5f) return true;
            if (budget <= 1e-4f) return false;
            if (!a.hasWp || dist(a.pos, a.wp) < 0.2f) {
                Vec2 wp;
                if (!nav.fieldStep(a.field, a.pos, wp)) { stuck(a, a.field); return false; }
                if (dist(wp, tg) > 3.0f && dist(wp, a.pos) > 1.5f) {   // keep a little to one side: no single file
                    Vec2 q = wp + perp(normalize(wp - a.pos)) * a.side;
                    const NavFloor& fl = nav.floors[a.floor];
                    if (fl.walk(fl.cellAt(q)) && nav.los(a.floor, a.pos, q)) wp = q;
                }
                a.wp = wp;
                a.hasWp = true;
            }
            Vec2 d = a.wp - a.pos;
            float l = len(d), mv = std::min(l, budget);
            if (l > 1e-4f) { a.pos += d * (mv / l); a.rot = atan2f(d.y, d.x); }
            budget -= mv;
            a.moved += mv;
        }
        return dist(a.pos, tg) < 0.5f;
    }

    bool walkPath(Pax& a, float& budget) {
        while (a.pi < (int)a.path.size()) {
            Vec2 d = a.path[a.pi] - a.pos;
            float l = len(d);
            if (l < 0.05f) { a.pi++; continue; }
            if (budget <= 1e-4f) return false;
            float mv = std::min(l, budget);
            a.pos += d * (mv / l);
            a.rot = atan2f(d.y, d.x);
            budget -= mv;
            a.moved += mv;
        }
        return true;
    }

    // A short walk around the furniture (not along a field).
    void walkTo(Pax& a, Vec2 to, int after, Vec2* last = nullptr) {
        TermNav& nav = *W.terms[a.term].nav;
        std::vector<Vec2> p;
        a.path.clear();
        if (nav.path(a.floor, a.pos, to, p, 20000) && p.size() >= 2) a.path.assign(p.begin() + 1, p.end());
        else a.path.push_back(to);
        if (last) a.path.push_back(*last);
        a.pi = 0;
        a.st = S_PATH;
        a.after = (unsigned char)after;
    }

    // ------------------------------------------------------------ lines and desks

    void join(int i, int qi) {
        Pax& a = W.pax[i];
        TermRt& T = W.terms[a.term];
        setHead(a, -1);
        T.q[qi].line.push_back(i);
        a.tJoin = S.now;
        a.queue = qi;
        a.qs = T.nav->queues[qi].length() + 0.9f;
        a.st = S_QUEUE;
    }

    int freeService(TermRt& T, const NavQueue& Q, Pax& a) {
        Flight* f = flight(a.flight);
        int n = (int)Q.services.size();
        for (int k = 0; k < n; k++) {
            int s = Q.services[(k + a.seed) % n];
            if (T.busy[s] >= 0 || !T.staffed[s]) continue;   // taken, or nobody works there
            const NavService& sv = T.nav->services[s];
            if (sv.kind == SV_GATEDESK && (!f || !f->gateOpen || sv.gate != f->gateItem)) continue;
            return s;
        }
        return -1;
    }

    void queues(float dt) {
        for (TermRt& T : W.terms)
            for (size_t qi = 0; qi < T.q.size(); qi++) {
                auto& line = T.q[qi].line;
                if (line.empty()) continue;
                const NavQueue& Q = T.nav->queues[qi];
                // the first in line steps up to a free position
                for (int guard = 0; guard < 4 && !line.empty(); guard++) {
                    int idx = line[0];
                    Pax& a = W.pax[idx];
                    if (a.qs > 0.25f || dist(a.pos, Q.pts[0]) > 1.2f) break;
                    int s = freeService(T, Q, a);
                    if (s < 0) break;
                    line.erase(line.begin());
                    const NavService& sv = T.nav->services[s];
                    {
                        PaxWorld::QRt& qr = T.q[qi];
                        float wt = (float)(S.now - a.tJoin);
                        qr.age((int)(S.now / 3600));
                        qr.served[0]++;
                        qr.waitSum[0] += wt;
                        qr.waitMax[0] = std::max(qr.waitMax[0], wt);
                        a.waited += wt;
                    }
                    T.busy[s] = idx;
                    a.svc = s;
                    a.path.clear();
                    if (dist(a.pos, sv.entry) > 0.4f && dist(sv.entry, sv.stand) > 0.1f) a.path.push_back(sv.entry);
                    a.path.push_back(sv.stand);
                    a.pi = 0;
                    a.st = S_PATH;
                    a.after = AF_SERVE;
                }
                Vec2 face = Q.services.empty() ? Vec2{1, 0} : T.nav->services[Q.services[0]].back * -1.0f;
                for (size_t k = 0; k < line.size(); k++) {
                    Pax& a = W.pax[line[k]];
                    a.qs = std::max((float)k * kQueuePitch, a.qs - 1.2f * dt);
                    Vec2 P = Q.at(a.qs), d = P - a.pos;
                    float l = len(d), mv = std::min(l, 1.7f * dt);
                    if (l > 1e-3f) a.pos += d * (mv / l);
                    a.walking = mv > 0.3f * dt;
                    a.dist += mv;
                    Vec2 ah = a.qs > 0.6f ? Q.at(a.qs - 0.6f) - P : face;
                    if (len(ah) > 0.05f) a.rot = atan2f(ah.y, ah.x);
                }
            }
    }

    void served(int i) {
        Pax& a = W.pax[i];
        TermRt& T = W.terms[a.term];
        const NavService& sv = T.nav->services[a.svc];
        if (T.busy[a.svc] == i) T.busy[a.svc] = -1;
        a.lastSvc = a.svc;
        a.svc = -1;
        a.queue = -1;
        a.path.clear();
        a.pi = 0;
        a.st = S_PATH;
        switch (sv.kind) {
            case SV_SECURITY:
                a.screened = true;
                if (a.extra) { a.path = {sv.via[0], sv.aside}; a.after = AF_ASIDE; }   // bag search at the side table
                else {
                    for (int k = 0; k < sv.nvia; k++) a.path.push_back(sv.via[k]);
                    a.path.push_back(sv.exit);
                    a.after = AF_RESUME;
                }
                break;
            case SV_PASSPORT:
            case SV_EGATE:
                a.stamped = true;
                a.path.push_back(sv.exit);
                a.after = AF_RESUME;
                break;
            case SV_CUSTOMS:
                a.path.push_back(sv.exit);
                a.after = AF_RESUME;
                break;
            case SV_GATEDESK:
                walkTo(a, sv.exit, AF_GATE);
                break;
            case SV_KIOSK:
                a.checked = true;
                a.goal = a.bags && !T.dropQueues.empty() ? G_BAGDROP : G_LOUNGE;
                a.path.push_back(sv.exit);
                a.after = AF_NEXT;
                break;
            default:
                a.checked = true;
                a.goal = G_LOUNGE;
                a.path.push_back(sv.exit);
                a.after = AF_NEXT;
                break;
        }
        if (a.missed && sv.kind != SV_GATEDESK) a.goal = G_EXIT;
    }

    // ------------------------------------------------------------ gate lounge, belt, doors

    int freeSeat(TermRt& T, int gi) {
        for (int si : T.gateSeats[gi]) if (T.seatBy[si] < 0) return si;
        return -1;
    }
    Vec2 standSpot(TermRt& T, int gi, const Pax& a, Vec2 from) {
        TermNav& nav = *T.nav;
        const NavGate& g = nav.gates[gi];
        float ang = hash01(a.seed + 21u) * 2 * kPi, r = 2.0f + 9.0f * hash01(a.seed + 23u);
        Vec2 q = nav.freeNear(g.floor, g.lounge + dirOf(ang) * r, 4);
        if (nav.regionAt(g.floor, q) != nav.regionAt(g.floor, nav.freeNear(g.floor, from, 4))) q = g.lounge;
        return q;
    }

    void settle(int i) {
        Pax& a = W.pax[i];
        TermRt& T = W.terms[a.term];
        TermNav& nav = *T.nav;
        Flight* f = flight(a.flight);
        int gi = f ? gateIndex(T, f->gateItem) : -1;
        if (gi < 0 || nav.gates[gi].floor != a.floor || dist(a.pos, nav.gates[gi].lounge) > 25) { next(i); return; }   // the gate has changed
        int seat = freeSeat(T, gi);
        if (seat >= 0) {
            T.seatBy[seat] = i;
            a.seat = seat;
            Vec2 sp = nav.seats[seat].pos;
            walkTo(a, nav.freeNear(a.floor, sp, 3), AF_SIT, &sp);
        } else walkTo(a, standSpot(T, gi, a, a.pos), AF_STAND);   // nowhere to sit: they stand near the gate
    }

    void toBelt(int i) {
        Pax& a = W.pax[i];
        TermRt& T = W.terms[a.term];
        const NavBelt& b = T.nav->belts[a.belt];
        std::vector<int>& use = T.beltUse[a.belt];
        int n = (int)b.slots.size(), half = n / 2, best = -1;
        for (int k = a.bside * half; k < (a.bside ? n : half); k++)
            if (best < 0 || use[k] < use[best] || (use[k] == use[best] && dist(b.slots[k], a.pos) < dist(b.slots[best], a.pos))) best = k;
        if (best < 0) { a.goal = G_EXIT; next(i); return; }
        a.slot = best;
        Vec2 back = dirOf(b.slotRot[best] + kPi);
        Vec2 q = T.nav->freeNear(a.floor, b.slots[best] + back * (0.75f * use[best]), 3);
        use[best]++;
        walkTo(a, q, AF_BELT);
    }

    void throughGate(int i) {
        Pax& a = W.pax[i];
        Flight* f = flight(a.flight);
        if (!f || f->doorsClosed || (f->streamGate < 0 && !f->busBoard) || a.missed) {   // too late
            if (f && !a.missed) { a.missed = true; f->paxMissed++; S.missedPax++; }
            a.goal = G_EXIT;
            next(i);
            return;
        }
        // by bus: who is through waits at the door until a bus has room (Sim::updParked sends them out)
        if (!f->busBoard) S.streams[f->streamGate].start.push_back(S.now + 0.3);
        f->paxGate++;
        if (!a.screened) { S.secBreaches++; S.book(L_PEN_BREACH, kBreachFine); }
        if (a.intl && !a.stamped) S.borderBreaches++;
        remove(i);
    }

    void finished(int i) {
        Pax& a = W.pax[i];
        TermRt& T = W.terms[a.term];
        TermNav& nav = *T.nav;
        switch (a.after) {
            case AF_NEXT: next(i); break;
            case AF_RESUME: route(a, a.goalField, a.goalArr); break;
            case AF_SERVE: {
                const NavService& sv = nav.services[a.svc];
                a.rot = sv.face;
                // one in ten takes longer: a document is missing, a bag must be opened
                a.extra = hash01(a.seed * 7u + (unsigned)sv.kind * 131u) < 0.1f;
                float dur = svcTime(sv.kind) * (0.75f + 0.5f * hash01(a.seed + (unsigned)sv.kind * 17u + 1u));
                if (a.extra && sv.kind != SV_SECURITY) dur += svcExtra(sv.kind) * (0.7f + 0.6f * hash01(a.seed + 5u));
                a.t1 = S.now + dur;
                a.st = S_SERVE;
                break;
            }
            case AF_ASIDE:
                a.rot = nav.services[a.lastSvc].face + kPi * 0.5f;
                a.t1 = S.now + svcExtra(SV_SECURITY) * (0.7f + 0.6f * hash01(a.seed + 5u));
                a.st = S_WAIT;
                a.after = AF_ASIDE2;
                break;
            case AF_ASIDE2:
                a.path = {nav.services[a.lastSvc].exit};
                a.pi = 0;
                a.st = S_PATH;
                a.after = AF_RESUME;
                break;
            case AF_SIT:
                if (a.seat < 0) { next(i); break; }
                a.pos = nav.seats[a.seat].pos;
                a.rot = nav.seats[a.seat].rot;
                a.seated = true;
                a.st = S_SEATED;
                break;
            case AF_STAND:
                a.rot = hash01(a.seed + 31u) * 2 * kPi;
                a.t1 = S.now + 30 + 30 * hash01(a.seed + 33u);
                a.st = S_STANDING;
                break;
            case AF_BELT:
                a.rot = nav.belts[a.belt].slotRot[a.slot];
                a.st = S_BELT;
                break;
            case AF_GATE: throughGate(i); break;
            default:   // out of the building
                if (!a.dep && a.intl && !a.stamped) S.borderBreaches++;
                remove(i);
                break;
        }
    }

    void arrived(int i) {
        Pax& a = W.pax[i];
        TermRt& T = W.terms[a.term];
        TermNav& nav = *T.nav;
        switch (a.arr) {
            case AR_PORTAL: {
                const NavPortal& p = nav.portals[a.portal];
                if (p.queue >= 0) { join(i, p.queue); break; }
                const NavLink& L = nav.links[p.link];
                setHead(a, -1);
                Vec2 keep = perp(normalize(p.out - p.in)) * (L.kind == 0 ? -0.9f : 0.0f);   // keep right on the stairs
                a.la = p.in + keep;
                a.lb = p.out + keep;
                a.lh0 = nav.floors[p.floorIn].base;
                a.lh1 = nav.floors[p.floorOut].base;
                a.lkind = L.kind;
                a.lfloor = p.floorOut;
                a.t0 = S.now;
                a.t1 = S.now + L.time * (L.kind == 1 ? 1.0f : 1.3f / a.speed);
                a.hidden = L.kind == 1;
                a.st = S_LINK;
                break;
            }
            case AR_QUEUE: join(i, a.tq); break;
            case AR_CONN: ride(i); break;
            case AR_LOUNGE: settle(i); break;
            case AR_BELT: toBelt(i); break;
            default: {
                const NavDoor& d = nav.doors[a.door];
                Vec2 sd = perp(d.out) * ((hash01(a.seed + 9u) - 0.5f) * 3.0f);
                a.path.clear();
                a.path.push_back(d.pos + sd * 0.6f);
                if (d.floor == 0) a.path.push_back(d.kerb + sd * 2.0f);
                a.pi = 0;
                a.doorWalk = true;
                a.st = S_PATH;
                a.after = AF_REMOVE;
                break;
            }
        }
    }

    // ------------------------------------------------------------ coming in

    // A departing passenger reaches the airport: at the door from which the way is shortest.
    void enter(int i) {
        Pax& a = W.pax[i];
        Flight* f = flight(a.flight);
        // in through the terminal with the entrance (for a satellite gate: the main one)
        if (f && f->landTerm >= 0 && f->landTerm < (int)W.terms.size()) a.term = (short)f->landTerm;
        TermRt& T = W.terms[a.term];
        TermNav& nav = *T.nav;
        bool gateOk = f && f->gateTerm >= 0 && f->gateTerm < (int)W.terms.size() && gateIndex(W.terms[f->gateTerm], f->gateItem) >= 0;
        if (!f || !gateOk || f->landTerm != a.term || f->doorsClosed || nav.doors.empty()) {
            if (f && !a.missed) { f->paxMissed++; S.missedPax++; }
            remove(i);
            return;
        }
        int gi = f->gateTerm == a.term ? gateIndex(T, f->gateItem) : -1;
        // how they check in: at home (hand baggage only), at a machine, or at a desk of their flight
        float r = hash01(a.seed * 3u + 11u);
        bool desk = !f->desks.empty(), kiosk = !T.kioskQueues.empty();
        a.kiosk = false;
        a.tIn = S.now;
        a.online = r < 0.25f;
        if (r < 0.25f || (!desk && !kiosk)) a.goal = G_LOUNGE;
        else if (kiosk && (r < 0.45f || !desk)) { a.goal = G_CHECKIN; a.kiosk = true; }
        else a.goal = G_CHECKIN;
        a.bags = a.goal == G_CHECKIN && (!a.kiosk || !T.dropQueues.empty()) && hash01(a.seed * 5u + 3u) < 0.7f;
        // the door is chosen by the way to the first thing they want: check-in, the gate, or (a
        // satellite gate) the airside connector
        int tf = -1;
        if (gi >= 0) tf = nav.field(nav.gates[gi].floor, nav.gates[gi].lounge);
        else if (!nav.conns.empty()) tf = nav.field(nav.conns[0].floor, nav.conns[0].at);
        if (a.goal == G_CHECKIN) {
            const std::vector<int>& c = a.kiosk ? T.kioskQueues : f->desks;
            tf = queueField(T, c[a.seed % c.size()]);
        }
        int best = -1;
        float bc = 9e8f;
        for (size_t di = 0; di < nav.doors.size(); di++) {
            int first;
            float c = (tf >= 0 ? nav.route(nav.doors[di].floor, nav.doors[di].inside, tf, T.pen, first) : 0.0f) + 25.0f * hash01(a.seed + (unsigned)di * 77u);
            if (c < bc) { bc = c; best = (int)di; }
        }
        if (best < 0) best = (int)(a.seed % nav.doors.size());   // no way in from any door: they stand there
        const NavDoor& d = nav.doors[best];
        Vec2 sd = perp(d.out) * ((hash01(a.seed + 9u) - 0.5f) * 3.0f);
        a.floor = (short)d.floor;
        a.path.clear();
        if (d.floor == 0) { a.pos = d.kerb + sd * 2.0f; a.path.push_back(d.pos + sd * 0.6f); }
        else a.pos = d.pos - d.out * 0.2f + sd * 0.6f;
        a.path.push_back(d.inside + sd * 0.3f);
        a.pi = 0;
        a.doorWalk = true;
        a.st = S_PATH;
        a.after = AF_NEXT;
    }

    Pax blank(const Flight& f, unsigned k, bool dep) {
        Pax a;
        a.alive = true;
        a.flight = f.id;
        a.dep = dep;
        a.intl = f.offer >= 0 && S.offers[f.offer].intl;
        // arriving ones step in at the gate; departing ones come in through the landside terminal
        a.term = (short)(dep && f.landTerm >= 0 ? f.landTerm : f.gateTerm);
        a.seed = hashU((unsigned)f.id * 7919u + k * 31u + (dep ? 5u : 77u));
        a.speed = 1.15f + 0.4f * hash01(a.seed + 1u);
        a.side = (hash01(a.seed + 2u) - 0.5f) * 1.6f;
        a.egate = hash01(a.seed + 3u) < 0.6f;
        a.delay = 5 + 110 * hash01(a.seed + 4u);
        return a;
    }

    // The passengers booked on a departure. Those who would already have come by now are at the gate.
    void create(Flight& f) {
        TermRt& T = W.terms[f.gateTerm];
        TermNav& nav = *T.nav;
        int gi = gateIndex(T, f.gateItem);
        f.paxInit = true;
        f.paxDep = f.paxOut;
        f.paxGate = f.paxMissed = 0;
        if (gi < 0) return;
        const NavGate& g = nav.gates[gi];
        if (f.landTerm < 0 || W.terms[f.landTerm].nav->doors.empty()) {
            f.paxMissed = f.paxDep;
            S.missedPax += f.paxDep;
            f.note = nav.doors.empty() ? "NO ENTRANCE DOOR IN THE GATE'S TERMINAL AND NO AIRSIDE CONNECTOR TO ONE THAT HAS: NO PASSENGERS"
                                       : "NO ENTRANCE DOOR IN THE TERMINAL: NO PASSENGERS";
            return;
        }
        // an aircraft that stands there when the day starts has part of its passengers aboard already
        float secs = S.paxBoardSecs(f);
        double plan = f.sdt - (f.paxDep * secs + 360);
        if (f.ph == Phase::Parked && f.debTotal == 0 && S.now > plan) f.paxPre = f.paxGate = std::min(f.paxDep, (int)((S.now - plan) / secs));
        for (int k = f.paxPre; k < f.paxDep; k++) {
            Pax a = blank(f, (unsigned)k, true);
            float u = 0.5f * (hash01(a.seed + 40u) + hash01(a.seed + 41u));
            a.t0 = f.sdt - (35.0 + 45.0 * u) * 60.0;
            if (a.t0 < S.now) {   // already here: sitting at the gate (or standing, when every seat is taken)
                a.term = (short)f.gateTerm;
                a.floor = (short)g.floor;
                a.screened = a.stamped = a.checked = true;
                a.tIn = a.t0;
                a.goal = G_LOUNGE;
                int i = add(a);
                Pax& b = W.pax[i];
                int seat = freeSeat(T, gi);
                if (seat >= 0) {
                    T.seatBy[seat] = i;
                    b.seat = seat;
                    b.pos = nav.seats[seat].pos;
                    b.rot = nav.seats[seat].rot;
                    b.seated = true;
                    b.st = S_SEATED;
                } else {
                    b.pos = standSpot(T, gi, b, g.lounge);
                    b.rot = hash01(b.seed + 31u) * 2 * kPi;
                    b.t1 = S.now + 30 + 30 * hash01(b.seed + 33u);
                    b.st = S_STANDING;
                }
            } else add(a);
        }
    }

    // An arriving passenger steps through the gate into the terminal.
    void arrive(Flight& f) {
        TermRt& T = W.terms[f.gateTerm];
        TermNav& nav = *T.nav;
        int gi = gateIndex(T, f.arrGate >= 0 ? f.arrGate : f.gateItem);
        if (gi < 0) gi = gateIndex(T, f.gateItem);
        if (gi < 0) return;
        const NavGate& g = nav.gates[gi];
        if (f.belt == -1) {   // the belt for this flight: the one that is reached soonest and is least crowded
            f.belt = -2;
            float bc = 1e8f;
            // the belts are in the landside terminal; from a satellite the way is counted from where the
            // connector lets them out there
            int lt = f.landTerm >= 0 ? f.landTerm : f.gateTerm;
            TermRt& L = W.terms[lt];
            TermNav& ln = *L.nav;
            int fl = g.floor;
            Vec2 from = g.inside;
            if (lt != f.gateTerm) {
                if (ln.conns.empty()) fl = -1;
                else { fl = ln.conns[0].floor; from = ln.conns[0].at; }
            }
            for (size_t b = 0; b < ln.belts.size() && fl >= 0; b++) {
                int first, waiting = 0;
                for (int u : L.beltUse[b]) waiting += u;
                float c = std::min(ln.route(fl, from, L.beltField[b * 2], L.pen, first), ln.route(fl, from, L.beltField[b * 2 + 1], L.pen, first));
                if (c < 1e8f && c + 4.0f * waiting < bc) { bc = c + 4.0f * waiting; f.belt = (int)b; }
            }
        }
        Pax a = blank(f, (unsigned)f.debSpawned, false);
        a.floor = (short)g.floor;
        a.pos = g.inside + perp(g.out) * ((hash01(a.seed + 9u) - 0.5f) * 1.6f);
        a.rot = atan2f(-g.out.y, -g.out.x);
        a.screened = true;
        a.tIn = S.now;
        a.bags = hash01(a.seed * 5u + 3u) < 0.7f;
        a.belt = f.belt;
        a.goal = a.bags && f.belt >= 0 ? G_BELT : G_EXIT;
        a.st = S_GO;
        next(add(a));
    }

    // ------------------------------------------------------------ one passenger, one step

    void step(int i, float dt) {
        Pax& a = W.pax[i];
        if (a.st == S_QUEUE || a.st == S_SEATED) return;
        float budget = a.speed * dt;
        a.moved = 0;
        for (int guard = 0; guard < 6 && a.alive; guard++) {
            bool again = false;
            TermRt& T = W.terms[a.term];   // (again each time: coming in or riding over changes the terminal)
            switch (a.st) {
                case S_RIDE:
                    if (S.now >= a.t1) { rideEnd(i); again = true; }
                    break;
                case S_PENDING:
                    if (S.now >= a.t0) { enter(i); again = true; }
                    break;
                case S_GO:
                    if (walkField(a, T, budget)) { arrived(i); again = true; }
                    break;
                case S_PATH:
                    if (walkPath(a, budget)) { finished(i); again = true; }
                    break;
                case S_SERVE:
                    if (S.now >= a.t1) { served(i); again = true; }
                    break;
                case S_WAIT:
                    if (S.now >= a.t1) { finished(i); again = true; }
                    break;
                case S_LINK: {
                    float u = a.t1 > a.t0 ? (float)((S.now - a.t0) / (a.t1 - a.t0)) : 1.0f;
                    if (u >= 1) {
                        a.floor = (short)a.lfloor;
                        a.pos = a.lb;
                        a.hidden = false;
                        route(a, a.goalField, a.goalArr);
                        again = true;
                        break;
                    }
                    Vec2 before = a.pos;
                    a.pos = lerp(a.la, a.lb, u);
                    float L = dist(a.la, a.lb), hu = L > 2.0f ? std::max(0.0f, std::min(1.0f, (u * L - 0.9f) / (L - 1.8f))) : u;
                    a.h = a.lh0 + (a.lh1 - a.lh0) * hu;
                    a.rot = atan2f(a.lb.y - a.la.y, a.lb.x - a.la.x);
                    a.moved += dist(before, a.pos);
                    break;
                }
                case S_STANDING:
                    if (S.now >= a.t1) {   // has a seat become free?
                        Flight* f = flight(a.flight);
                        int gi = f ? gateIndex(T, f->gateItem) : -1;
                        a.t1 = S.now + 40;
                        if (gi >= 0 && a.goal == G_LOUNGE && !f->gateOpen && freeSeat(T, gi) >= 0) { settle(i); again = true; }
                    }
                    break;
                case S_BELT: {
                    Flight* f = flight(a.flight);
                    if (!f || f->ph > Phase::PushWait || (f->bagsOut && S.now >= f->tBags + a.delay)) {
                        detach(i);
                        a.goal = G_EXIT;
                        next(i);
                        again = true;
                    }
                    break;
                }
                case S_STUCK:
                    if (a.stuckSince >= 0 && S.now - a.stuckSince > 900) { S.trapped++; remove(i); break; }
                    if (S.now >= a.t1) { next(i); again = a.st != S_STUCK; }
                    break;
                default: break;
            }
            if (!again) break;
        }
        a.walking = a.moved > 0.25f * dt;
        a.dist += a.moved;
    }

    // ------------------------------------------------------------ flights

    // Check-in lines for a flight, in its landside terminal (f.desks: queue indices there).
    void assignDesks(Flight& f) {
        f.desks.clear();
        if (f.landTerm < 0 || f.landTerm >= (int)W.terms.size()) return;
        TermRt& T = W.terms[f.landTerm];
        TermNav& nav = *T.nav;
        std::vector<std::pair<float, int>> common;
        for (int qi : T.ciQueues) {
            const NavQueue& Q = nav.queues[qi];
            int al = nav.services[Q.services[0]].airline;
            if (al >= 0) { if (al == f.airline) f.desks.push_back(qi); continue; }   // a desk that belongs to an airline
            float load = 0;
            for (int id : T.q[qi].flights) if (Flight* g = flight(id)) load += (float)g->paxOut;
            common.push_back({load / (float)Q.services.size(), qi});
        }
        if (f.desks.empty()) {   // no desks of its own: common-use lines, the least busy first
            std::sort(common.begin(), common.end());
            size_t want = f.paxOut > 110 ? 2 : 1;
            for (size_t k = 0; k < common.size() && k < want; k++) f.desks.push_back(common[k].second);
        }
        for (int qi : f.desks) T.q[qi].flights.push_back(f.id);
    }
    void releaseDesks(Flight& f) {
        for (auto& T : W.terms)   // (wherever they were: the landside terminal may have changed)
            for (auto& q : T.q) q.flights.erase(std::remove(q.flights.begin(), q.flights.end(), f.id), q.flights.end());
    }

    // Passengers who are not at the gate when the flight cannot wait any longer are left behind.
    void cut(Flight& f, bool everyone) {
        int n = 0;
        for (size_t i = 0; i < W.pax.size(); i++) {
            Pax& a = W.pax[i];
            if (!a.alive || !a.dep || a.flight != f.id || a.missed) continue;
            bool boarding = a.goal == G_BOARD && a.st != S_STUCK;
            if (boarding && !everyone) continue;
            a.missed = true;
            n++;
            if (a.st == S_PENDING) { remove((int)i); continue; }
            if (a.st == S_LINK || a.st == S_RIDE || a.st == S_SERVE || (a.st == S_PATH && a.after != AF_SIT && a.after != AF_STAND)) { a.goal = G_EXIT; continue; }   // they turn round at the next decision
            detach((int)i);
            a.goal = G_EXIT;
            next((int)i);
        }
        if (n > 0) {
            f.paxMissed += n;
            S.missedPax += n;
            char b[120];
            snprintf(b, sizeof b, "LEFT %d PASSENGERS BEHIND: NOT AT THE GATE %d MIN AFTER DEPARTURE TIME", f.paxMissed, S.opt[OT_LATEWAIT]);
            f.note = b;
        }
    }

    // The gate (or the stand) of a flight has changed: its passengers go to the new gate.
    void regate(Flight& f) {
        for (size_t i = 0; i < W.pax.size(); i++) {
            Pax& a = W.pax[i];
            if (!a.alive || !a.dep || a.flight != f.id || a.st == S_PENDING || a.goal == G_EXIT) continue;
            if (a.goal != G_LOUNGE && a.goal != G_BOARD) continue;
            if (a.st == S_LINK || a.st == S_RIDE || a.st == S_SERVE) { a.goal = G_LOUNGE; continue; }
            if (a.st == S_PATH && a.after != AF_SIT && a.after != AF_STAND) { if (a.after != AF_GATE) a.goal = G_LOUNGE; continue; }
            detach((int)i);
            a.goal = G_LOUNGE;
            next((int)i);
        }
    }

    void flightTick(Flight& f, std::map<int, std::vector<int>>& waiting) {
        if (f.airline < 0 || !f.ac) return;
        bool gone = f.ph == Phase::Done || f.ph == Phase::Cancelled;
        if (!gone && f.ph <= Phase::PushWait) {
            int oldT = f.gateTerm, oldG = f.gateItem, oldL = f.landTerm;
            S.paxGate(f);
            if (oldL != f.landTerm && oldL >= 0 && f.ciOpen && !f.ciDone) { releaseDesks(f); f.ciOpen = false; }   // check-in opens again over there
            if (f.paxInit && (oldT != f.gateTerm || oldG != f.gateItem)) regate(f);
        }
        if (f.gateItem < 0) return;
        TermRt& T = W.terms[f.gateTerm];
        // arriving passengers step in at the gate as they reach it
        if (!f.termStreams.empty()) {
            int fin = 0;
            for (int si : f.termStreams) fin += S.streamCount(si, true);
            while (f.debSpawned < fin) { arrive(f); f.debSpawned++; }
        }
        if (gone || f.ph > Phase::PushWait) {
            if (f.ciOpen && !f.ciDone) { f.ciDone = true; releaseDesks(f); }
            if (f.paxInit && !f.lastCall) { f.lastCall = true; cut(f, true); }
            return;
        }
        // check-in is open from 90 to 30 minutes before departure (the COO may change both)
        double ciOpen = S.opt[OT_CIOPEN] * 60.0, ciClose = S.opt[OT_CICLOSE] * 60.0;
        if (!f.ciOpen && !f.ciDone && S.now >= f.sdt - ciOpen && S.now < f.sdt - ciClose) { f.ciOpen = true; assignDesks(f); }
        if (f.ciOpen && !f.ciDone && S.now >= f.sdt - ciClose) { f.ciDone = true; releaseDesks(f); }
        if (!f.paxInit && S.now >= f.sdt - 5100 && !f.doorsClosed) create(f);
        if (!f.paxInit) return;
        int gi = gateIndex(T, f.gateItem);
        if (gi >= 0 && f.ph == Phase::Parked && S.now >= f.tBoardPlan - 600 && !f.doorsClosed) T.gateStaff[gi] = 1;
        // the gate is open: passengers are called to the gate desk a few at a time
        if (f.gateOpen && gi >= 0) {
            int nq = 0, pos = 0;
            for (int qi : T.gateQueues[gi]) { nq += (int)T.q[qi].line.size() + T.q[qi].heading; pos += (int)T.nav->queues[qi].services.size(); }
            int cap = (S.now > f.sdt - 420 ? 14 : 9) * std::max(1, pos);
            auto it = waiting.find(f.id);
            if (it != waiting.end())
                for (int idx : it->second) {
                    if (nq >= cap) break;
                    Pax& a = W.pax[idx];
                    if (!a.alive || (a.st != S_SEATED && a.st != S_STANDING)) continue;
                    detach(idx);
                    a.goal = G_BOARD;
                    next(idx);
                    nq++;
                }
        }
        // ten minutes after departure time (the COO may change that) the flight does not wait any longer
        double lateWait = S.opt[OT_LATEWAIT] * 60.0;
        if (!f.cutDone && S.now >= f.sdt + lateWait && !f.doorsClosed) { f.cutDone = true; cut(f, false); }
        if (!f.lastCall && S.now >= f.sdt + lateWait + 600 && !f.doorsClosed) { f.lastCall = true; cut(f, true); }
        if (!f.lastCall && f.doorsClosed) { f.lastCall = true; cut(f, true); }
    }

    void tick() {
        std::map<int, std::vector<int>> waiting;
        std::map<int, bool> known;
        for (auto& f : S.flights) known[f.id] = true;
        for (size_t i = 0; i < W.pax.size(); i++) {
            Pax& a = W.pax[i];
            if (!a.alive) continue;
            if (a.st != S_SEATED && a.st != S_STANDING) continue;
            if (!known.count(a.flight)) { detach((int)i); a.goal = G_EXIT; next((int)i); continue; }   // the flight no longer exists
            if (a.dep && a.goal == G_LOUNGE) waiting[a.flight].push_back((int)i);
        }
        for (TermRt& T : W.terms) {
            TermNav& nav = *T.nav;
            for (size_t p = 0; p < nav.portals.size(); p++) {
                int q = nav.portals[p].queue;
                float w = q >= 0 ? queueWait(T, q) : 0.0f;
                T.pen[p] = w;
                T.penNoE[p] = w + (q >= 0 && nav.queues[q].kind == SV_EGATE ? 1e5f : 0.0f);
            }
            std::fill(T.gateStaff.begin(), T.gateStaff.end(), 0);
        }
        for (auto& f : S.flights) flightTick(f, waiting);
        // Who is at work. Every desk, lane and booth that is wanted gets its people as long as HR has
        // hired enough of them: first the positions that are serving somebody, then one position for
        // every line, then the second ones, and so on. A position without staff stays closed.
        int left[SR_COUNT];
        for (int r = 0; r < SR_COUNT; r++) left[r] = S.hired[r];
        struct Want { int key, term, s; };
        std::vector<Want> wants;
        for (size_t ti = 0; ti < W.terms.size(); ti++) {
            TermRt& T = W.terms[ti];
            TermNav& nav = *T.nav;
            for (size_t s = 0; s < nav.services.size(); s++) {
                const NavService& sv = nav.services[s];
                bool on = true;
                if (sv.kind == SV_CHECKIN) on = sv.queue >= 0 && (!T.q[sv.queue].flights.empty() || !T.q[sv.queue].line.empty() || T.busy[s] >= 0);
                else if (sv.kind == SV_GATEDESK) {
                    int gi = gateIndex(T, sv.gate);
                    on = (gi >= 0 && T.gateStaff[gi]) || T.busy[s] >= 0;
                }
                T.staffed[s] = on && sv.nstaff == 0 ? 1 : 0;   // machines need nobody
                if (!on || sv.nstaff == 0) continue;
                int k = 0;
                if (sv.queue >= 0) {
                    const std::vector<int>& qs = nav.queues[sv.queue].services;
                    k = (int)(std::find(qs.begin(), qs.end(), (int)s) - qs.begin());
                }
                wants.push_back({T.busy[s] >= 0 ? -1 : k, (int)ti, (int)s});
            }
        }
        std::stable_sort(wants.begin(), wants.end(), [](const Want& a, const Want& b) { return a.key < b.key; });
        for (auto& w : wants) {
            const NavService& sv = W.terms[w.term].nav->services[w.s];
            int role = staffRoleOf(sv);
            if (left[role] < sv.nstaff) continue;
            left[role] -= sv.nstaff;
            W.terms[w.term].staffed[w.s] = 1;
        }
    }

    void update(float dt) {
        bool tk = (long long)S.now != (long long)(S.now - dt);
        if (tk) tick();
        queues(dt);
        for (size_t i = 0; i < W.pax.size(); i++)
            if (W.pax[i].alive) step((int)i, dt);
        S.book(L_RENT, (double)W.rent * dt / 86400.0);
    }
};

// ---------------------------------------------------------------- the simulation's side

void Sim::paxReset() {
    if (!pw) pw = std::make_shared<PaxWorld>();
    for (auto& f : flights) f.desks.clear();
    PaxOps{*this, *pw}.reset();
}

void Sim::paxRehome() {
    if (!pw) { paxReset(); return; }
    PaxOps{*this, *pw}.rehome();
}

void Sim::paxUpdate(float dt) {
    if (!pw || dt <= 0) return;
    PaxOps{*this, *pw}.update(dt);
}

void Sim::paxGate(Flight& f) const {
    f.gateTerm = f.gateItem = f.arrGate = f.landTerm = -1;
    if (f.airline < 0 || !pw) return;
    int si = standIndex(f.stand);
    if (si < 0) return;
    const PolyArea* t = nullptr;
    int fi = 0;
    int intl = f.offer >= 0 && offers[f.offer].intl ? 1 : 0;
    const TermItem* g = ap->gateOfStand(ap->stands[si], &t, &fi, false, intl);
    if (!g || !t) return;
    int ti = (int)(t - ap->terminals.data());
    if (ti < 0 || ti >= (int)pw->terms.size() || !pw->terms[ti].nav->gate(g->id)) return;
    f.gateTerm = ti;
    f.gateItem = g->id;
    f.landTerm = PaxOps::landOf(*pw, ti);
    // a bridge that serves two floors: the gate the arriving passengers come in through (by the bridge's use)
    const PolyArea* t2 = nullptr;
    const TermItem* ga = ap->gateOfStand(ap->stands[si], &t2, nullptr, true, intl);
    f.arrGate = ga && t2 == t && pw->terms[ti].nav->gate(ga->id) ? ga->id : g->id;
}

float Sim::paxBoardSecs(const Flight& f) const {
    if (f.gateItem < 0 || !pw || f.gateTerm < 0) return 1.0f / 0.30f;
    const TermNav& nav = *pw->terms[f.gateTerm].nav;
    int n = 0;
    for (auto& s : nav.services) if (s.kind == SV_GATEDESK && s.gate == f.gateItem) n++;
    return (svcTime(SV_GATEDESK) + 0.1f * svcExtra(SV_GATEDESK) + 2.6f) / (float)std::max(1, n);
}

void Sim::paxPeople(std::vector<SimPerson>& out) const {
    if (!pw) return;
    for (size_t pi = 0; pi < pw->pax.size(); pi++) {
        const Pax& a = pw->pax[pi];
        if (!a.alive || a.st == S_PENDING || a.hidden) continue;
        const PaxWorld::TermRt& T = pw->terms[a.term];
        SimPerson sp;
        sp.pos = a.pos;
        sp.rot = a.rot;
        sp.seed = a.seed;
        bool outside = a.doorWalk && !pointInPoly(a.pos, T.poly->pts);
        sp.floor = outside ? -1 : a.floor;
        sp.h = outside ? 0.0f : T.nav->floors[a.floor].base + kSkin;
        if (a.st == S_LINK) {
            sp.h = a.h + kSkin;
            if (S_LINK == a.st && a.t1 > a.t0 && (now - a.t0) / (a.t1 - a.t0) > 0.5) sp.floor = a.lfloor;
        }
        sp.walking = a.walking;
        sp.seated = a.seated;
        sp.phase = a.dist * 4.4f + (float)(a.seed % 7);
        sp.role = a.seed % 6 == 0 ? R_BUSINESS : R_PAX;
        sp.pax = (int)pi;
        out.push_back(sp);
    }
    // the people who work at the desks and checkpoints
    for (auto& T : pw->terms) {
        const TermNav& nav = *T.nav;
        for (size_t s = 0; s < nav.services.size(); s++) {
            const NavService& sv = nav.services[s];
            if (!T.staffed[s]) continue;
            for (int k = 0; k < sv.nstaff; k++) {
                SimPerson sp;
                sp.pos = sv.staff[k];
                sp.rot = sv.staffRot[k];
                sp.h = nav.floors[sv.floor].base + kSkin;
                sp.floor = sv.floor;
                sp.walking = false;
                sp.role = sv.staffRole == NS_SECURITY ? R_SECURITY : sv.staffRole == NS_POLICE ? R_POLICE : R_AGENT;
                sp.seed = hashU((unsigned)sv.item * 31u + (unsigned)s * 7u + (unsigned)k);
                sp.phase = (float)(sp.seed % 11);
                out.push_back(sp);
            }
        }
    }
}

PaxCount Sim::paxCount() const {
    PaxCount c;
    if (!pw) return c;
    for (auto& a : pw->pax) {
        if (!a.alive || a.st == S_PENDING) continue;
        c.inside++;
        if (a.st == S_QUEUE || a.st == S_SERVE) c.queuing++;
        else if (a.st == S_SEATED) c.seated++;
        else if (a.st == S_STANDING || a.st == S_BELT || a.st == S_STUCK) c.standing++;
        else c.walking++;
    }
    return c;
}

float Sim::rentPerDay() const { return pw ? pw->rent : 0.0f; }
double Sim::shopArea() const { return pw ? pw->shopArea : 0.0; }

static int termIndexOf(const Airport* ap, int termId) {
    for (size_t i = 0; ap && i < ap->terminals.size(); i++) if (ap->terminals[i].id == termId) return (int)i;
    return -1;
}

std::string Sim::deskLabel(int termId, int itemId) const {
    int ti = termIndexOf(ap, termId);
    if (!pw || ti < 0 || ti >= (int)pw->terms.size()) return "";
    const PaxWorld::TermRt& T = pw->terms[ti];
    const TermNav& nav = *T.nav;
    for (auto& g : nav.gates) {
        if (g.item != itemId) continue;
        for (auto& f : flights)
            if (f.gateItem == itemId && f.gateTerm == ti && (f.ph == Phase::Parked || f.ph == Phase::PushWait))
                return f.call + " " + hhmm(f.sdt) + (f.doorsClosed ? " CLOSED" : f.gateOpen ? " BOARDING" : "");
        return "";
    }
    for (auto& sv : nav.services) {
        if (sv.item != itemId || sv.queue < 0) continue;
        if (sv.kind == SV_GATEDESK) {
            for (auto& f : flights)
                if (f.gateItem == sv.gate && f.gateTerm == ti && (f.ph == Phase::Parked || f.ph == Phase::PushWait))
                    return f.call + (f.doorsClosed ? " CLOSED" : f.gateOpen ? " BOARDING" : " " + hhmm(f.sdt));
            return "";
        }
        if (sv.kind != SV_CHECKIN) return "";
        std::string s;
        int n = 0;
        for (int id : T.q[sv.queue].flights)
            if (const Flight* f = flightById(id)) { if (n++ < 3) s += (s.empty() ? "" : " ") + f->call; }
        if (n > 3) s += " +";
        if (!s.empty()) return s;
        return sv.airline >= 0 ? std::string(airline(sv.airline).name) : "CLOSED";
    }
    return "";
}

int Sim::lineAt(int termId, int itemId) const {
    int ti = termIndexOf(ap, termId);
    if (!pw || ti < 0 || ti >= (int)pw->terms.size()) return 0;
    const PaxWorld::TermRt& T = pw->terms[ti];
    for (auto& sv : T.nav->services)
        if (sv.item == itemId && sv.queue >= 0) return (int)T.q[sv.queue].line.size();
    return 0;
}

std::string Sim::paxWarning() const {
    if (!pw) return "";
    // passengers who are stuck right now: the most common reason, with what to build
    std::map<int, int> n;
    int total = 0;
    for (auto& a : pw->pax)
        if (a.alive && a.st == S_STUCK && a.why >= 0) { n[a.why]++; total++; }
    if (total) {
        int best = n.begin()->first;
        for (auto& e : n) if (e.second > n[best]) best = e.first;
        char b[64];
        snprintf(b, sizeof b, "%d PASSENGER%s CANNOT FIND A WAY: ", total, total == 1 ? "" : "S");
        return b + pw->whys[best];
    }
    for (auto& T : pw->terms)
        for (auto& is : T.nav->issues) return T.poly->name + ": " + is.text;
    return "";
}

std::string Sim::flightPax(const Flight& f) const {
    if (!pw || f.airline < 0) return "";
    int pend = 0, way = 0, gate = 0, line = 0, belt = 0, out = 0;
    for (auto& a : pw->pax) {
        if (!a.alive || a.flight != f.id) continue;
        if (!a.dep) { if (a.st == S_BELT) belt++; else out++; continue; }
        if (a.goal == G_EXIT) continue;
        if (a.st == S_PENDING) pend++;
        else if (a.goal == G_BOARD) line++;
        else if (a.st == S_SEATED || a.st == S_STANDING) gate++;
        else way++;
    }
    char b[200];
    std::string s;
    if (f.paxInit) {
        snprintf(b, sizeof b, "DEPARTING: %d NOT HERE YET, %d ON THE WAY, %d AT THE GATE, %d IN THE GATE LINE, %d THROUGH", pend, way, gate, line, f.paxGate);
        s = b;
        if (f.paxMissed > 0) { snprintf(b, sizeof b, ", %d LEFT BEHIND", f.paxMissed); s += b; }
    }
    if (belt + out > 0) {
        snprintf(b, sizeof b, "%sARRIVED: %d AT THE BELT, %d WALKING OUT", s.empty() ? "" : "   ", belt, out);
        s += b;
    }
    return s;
}

std::string Sim::paxDump() const {
    if (!pw) return "";
    PaxCount c = paxCount();
    char b[300];
    snprintf(b, sizeof b, "PAX inside %d  walking %d  in line %d  seated %d  standing %d | unscreened %d  border %d  missed %d  trapped %d | rent/day %.0f\n",
             c.inside, c.walking, c.queuing, c.seated, c.standing, secBreaches, borderBreaches, missedPax, trapped, rentPerDay());
    std::string s = b;
    for (auto& T : pw->terms) {
        const TermNav& nav = *T.nav;
        int stuck = 0;
        for (auto& a : pw->pax) if (a.alive && a.st == S_STUCK) stuck++;
        s += "LINES";
        for (size_t qi = 0; qi < T.q.size(); qi++) {
            if (T.q[qi].line.empty() && T.q[qi].heading == 0) continue;
            snprintf(b, sizeof b, "  %s#%d %d(+%d)", svcName(nav.queues[qi].kind), (int)qi, (int)T.q[qi].line.size(), T.q[qi].heading);
            s += b;
            if (nav.queues[qi].kind == SV_GATEDESK && !T.q[qi].line.empty()) {   // who is first, and what the desks do
                const Pax& h = pw->pax[T.q[qi].line[0]];
                const Flight* f = flightById(h.flight);
                snprintf(b, sizeof b, "[first %s %.1f m gate %s qs %.2f; desks", f ? f->call.c_str() : "?", dist(h.pos, nav.queues[qi].pts[0]), f && f->gateOpen ? "open" : "shut", h.qs);
                s += b;
                for (int sv : nav.queues[qi].services) { snprintf(b, sizeof b, " %d:%s%s", sv, T.busy[sv] >= 0 ? "busy" : "free", T.staffed[sv] ? "" : "/nostaff"); s += b; }
                s += "]";
            }
        }
        snprintf(b, sizeof b, "  | stuck %d\n", stuck);
        s += b;
    }
    return s;
}

// ---------------------------------------------------------------- staff, reports, one passenger

// The people the desks, lanes and booths need when all of them are open.
void Sim::paxStaffNeed(int need[SR_COUNT]) const {
    if (!pw) return;
    for (auto& T : pw->terms)
        for (auto& sv : T.nav->services) need[PaxOps::staffRoleOf(sv)] += sv.nstaff;
}

// The people of a role who are at a desk right now (positions = how many desks that is).
int Sim::servicesOpen(int role, int* positions) const {
    int n = 0, p = 0;
    if (pw)
        for (auto& T : pw->terms)
            for (size_t s = 0; s < T.nav->services.size(); s++) {
                const NavService& sv = T.nav->services[s];
                if (sv.nstaff == 0 || !T.staffed[s] || PaxOps::staffRoleOf(sv) != role) continue;
                n += sv.nstaff;
                p++;
            }
    if (positions) *positions = p;
    return n;
}

// Lines and waiting times of this hour and the one before, one row for every kind of desk.
void Sim::queueReports(std::vector<QueueReport>& out) const {
    out.clear();
    if (!pw) return;
    int hour = (int)(now / 3600);
    for (int k = 0; k < SV_KINDS; k++) {
        QueueReport r;
        r.kind = k;
        float sum = 0;
        for (auto& T : pw->terms) {
            const TermNav& nav = *T.nav;
            for (size_t s = 0; s < nav.services.size(); s++) {
                if (nav.services[s].kind != k) continue;
                r.positions++;
                if (T.staffed[s]) r.open++;
            }
            for (size_t qi = 0; qi < nav.queues.size(); qi++) {
                if (nav.queues[qi].kind != k) continue;
                const PaxWorld::QRt& q = T.q[qi];
                int n = (int)q.line.size();
                r.inLine += n;
                r.longest = std::max(r.longest, n);
                for (int b = 0; b < 2; b++) {
                    if (q.hour - b != hour && q.hour - b != hour - 1) continue;   // older than last hour
                    r.served += q.served[b];
                    sum += q.waitSum[b];
                    r.maxWait = std::max(r.maxWait, q.waitMax[b]);
                }
                // those still standing in the line count with what they have waited so far
                for (int pi : q.line) r.maxWait = std::max(r.maxWait, (float)(now - pw->pax[pi].tJoin));
            }
        }
        r.avgWait = r.served > 0 ? sum / (float)r.served : 0.0f;
        if (r.positions > 0) out.push_back(r);
    }
}

// What one passenger is doing, in a few lines (first line = who, second = what right now).
bool Sim::paxInfo(int idx, unsigned seed, std::vector<std::string>& lines, Vec2* pos, int* floor, float* h, int* flightId) const {
    lines.clear();
    if (!pw || idx < 0 || idx >= (int)pw->pax.size()) return false;
    const Pax& a = pw->pax[idx];
    if (!a.alive || a.seed != seed || a.st == S_PENDING) return false;
    const PaxWorld::TermRt& T = pw->terms[a.term];
    const TermNav& nav = *T.nav;
    if (pos) *pos = a.pos;
    if (floor) *floor = a.floor;
    if (h) *h = a.st == S_LINK ? a.h + kSkin : nav.floors[a.floor].base + kSkin;
    if (flightId) *flightId = a.flight;
    const Flight* f = flightById(a.flight);
    char b[240];
    std::string gate = "-";
    if (f && f->gateTerm == a.term)
        if (const NavGate* g = nav.gate(a.dep ? f->gateItem : (f->arrGate >= 0 ? f->arrGate : f->gateItem))) gate = g->name;

    // who
    if (a.dep)
        snprintf(b, sizeof b, "PASSENGER FOR %s  %s  DEPARTS %s  GATE %s%s", f ? f->call.c_str() : "?", a.intl ? "INTERNATIONAL" : "DOMESTIC",
                 f ? hhmm(f->sdt).c_str() : "-", gate.c_str(), a.bags ? "  HAS A BAG TO CHECK" : "");
    else
        snprintf(b, sizeof b, "ARRIVED ON %s  %s  THROUGH GATE %s%s", f ? f->call.c_str() : "?", a.intl ? "INTERNATIONAL" : "DOMESTIC", gate.c_str(),
                 a.bags ? "  HAS A BAG ON THE BELT" : "  HAND LUGGAGE ONLY");
    lines.push_back(b);

    // what right now
    auto goalText = [&]() -> std::string {
        if (a.arr == AR_PORTAL && a.portal >= 0 && a.portal < (int)nav.portals.size()) {
            const NavPortal& p = nav.portals[a.portal];
            if (p.queue >= 0) return std::string("WALKING TO ") + svcName(nav.queues[p.queue].kind);
            if (p.link >= 0) {
                const NavLink& l = nav.links[p.link];
                return l.kind == 1 ? "WALKING TO THE LIFT" : l.kind == 2 ? "WALKING TO THE DOOR" : l.kind == 3 ? "WALKING TO THE MOVING WALKWAY" : "WALKING TO THE STAIRS";
            }
        }
        if (a.arr == AR_QUEUE && a.tq >= 0 && a.tq < (int)nav.queues.size()) return std::string("WALKING TO ") + svcName(nav.queues[a.tq].kind);
        if (a.arr == AR_CONN && a.dest >= 0 && a.dest < (int)pw->terms.size())
            return "WALKING TO THE AIRSIDE CONNECTOR, FOR " + pw->terms[a.dest].poly->name +
                   (a.goal == G_LOUNGE || a.goal == G_BOARD ? " (THE GATE IS THERE)" : a.goal == G_BELT ? " (THE BAGGAGE BELT IS THERE)" : "");
        switch (a.goal) {
            case G_CHECKIN: return a.kiosk ? "WALKING TO A CHECK-IN KIOSK" : "WALKING TO CHECK-IN";
            case G_BAGDROP: return "WALKING TO THE BAG DROP";
            case G_LOUNGE: return "WALKING TO THE GATE";
            case G_BOARD: return "WALKING TO THE GATE DESK";
            case G_BELT: return "WALKING TO THE BAGGAGE BELT";
            default: return a.missed ? "MISSED THE FLIGHT - WALKING OUT" : "WALKING OUT OF THE TERMINAL";
        }
    };
    std::string now_;
    switch (a.st) {
        case S_QUEUE: {
            int place = 0, n = 0, kind = 0, open = 0, posn = 0;
            if (a.queue >= 0 && a.queue < (int)T.q.size()) {
                const std::vector<int>& line = T.q[a.queue].line;
                n = (int)line.size();
                place = (int)(std::find(line.begin(), line.end(), idx) - line.begin()) + 1;
                kind = nav.queues[a.queue].kind;
                for (int s : nav.queues[a.queue].services) { posn++; if (T.staffed[s]) open++; }
            }
            snprintf(b, sizeof b, "IN LINE AT %s: PLACE %d OF %d, WAITING %.0f MIN (%d OF %d %s OPEN)", svcName(kind), place, n, (now - a.tJoin) / 60.0,
                     open, posn, kind == SV_SECURITY ? "LANES" : kind == SV_KIOSK || kind == SV_EGATE ? "MACHINES" : "DESKS");
            now_ = b;
            break;
        }
        case S_SERVE:
            now_ = std::string("BEING SERVED AT ") + (a.svc >= 0 && a.svc < (int)nav.services.size() ? svcName(nav.services[a.svc].kind) : "A DESK");
            if (a.extra) now_ += " (IT TAKES LONGER: A CLOSER CHECK)";
            break;
        case S_WAIT: now_ = "BAG IS BEING SEARCHED AT THE SIDE TABLE"; break;
        case S_LINK: now_ = a.lkind == 1 ? "IN THE LIFT" : a.lkind == 2 ? "GOING THROUGH A ONE-WAY DOOR" : a.lkind == 3 ? "ON THE MOVING WALKWAY" : "ON THE STAIRS"; break;
        case S_RIDE: {
            bool tunnel = dist(a.la, a.lb) <= kConnectorTunnel;
            std::string to = a.dest >= 0 && a.dest < (int)pw->terms.size() ? pw->terms[a.dest].poly->name : std::string("THE OTHER TERMINAL");
            snprintf(b, sizeof b, "%s TO %s, %.0f S TO GO", tunnel ? "IN THE WALKWAY TUNNEL" : "ON THE AIRSIDE TRAIN", to.c_str(), std::max(0.0, a.t1 - now));
            now_ = b;
            break;
        }
        case S_SEATED: now_ = f && f->gateOpen ? "SITTING AT THE GATE - BOARDING HAS STARTED" : "SITTING AT THE GATE, WAITING FOR BOARDING"; break;
        case S_STANDING: now_ = "STANDING AT THE GATE - NO FREE SEAT NEARBY (ADD SEATS)"; break;
        case S_BELT: now_ = "WAITING FOR THE BAG AT THE BELT"; break;
        case S_STUCK:
            now_ = "CANNOT FIND A WAY: ";
            now_ += a.why >= 0 && a.why < (int)pw->whys.size() ? pw->whys[a.why] : std::string("SEE THE ! MARKS IN THE TERMINAL EDITOR (TAB, SELECT THE TERMINAL, EDIT FLOORS)");
            break;
        default: now_ = goalText(); break;
    }
    // a stuck passenger: what is wrong on one line, what to build on the next
    size_t adv = now_.find(" DO THIS:");
    if (adv != std::string::npos) {
        lines.push_back("NOW: " + now_.substr(0, adv));
        lines.push_back(now_.substr(adv + 1));
    } else lines.push_back("NOW: " + now_);

    // what is done and what comes next
    if (a.dep) {
        std::string done = a.checked ? (a.online ? "CHECKED IN ONLINE" : a.kiosk ? "CHECKED IN AT A KIOSK" : "CHECKED IN AT THE DESK") : "NOT CHECKED IN YET";
        done += a.screened ? ", THROUGH SECURITY" : ", NOT THROUGH SECURITY YET";
        if (a.intl) done += a.stamped ? ", PASSPORT CHECKED" : ", PASSPORT NOT CHECKED YET";
        lines.push_back("DONE: " + done);
        if (f) {
            double left = f->sdt - now;
            if (a.missed) snprintf(b, sizeof b, "THE FLIGHT LEFT WITHOUT THIS PASSENGER");
            else if (left >= 0) snprintf(b, sizeof b, "%.0f MIN UNTIL DEPARTURE TIME", left / 60.0);
            else snprintf(b, sizeof b, "DEPARTURE TIME WAS %.0f MIN AGO - THE FLIGHT WAITS %d MIN FOR LATE PASSENGERS", -left / 60.0, opt[OT_LATEWAIT]);
            lines.push_back(b);
        }
    } else {
        lines.push_back(a.intl ? (a.stamped ? "DONE: PASSPORT CHECKED" : "NEXT: PASSPORT CONTROL, THEN THE BAGS") : a.goal == G_BELT ? "NEXT: THE BAGGAGE BELT" : "NEXT: THE WAY OUT");
    }
    snprintf(b, sizeof b, "IN THE BUILDING FOR %.0f MIN, OF THAT %.0f MIN IN LINES", std::max(0.0, now - a.tIn) / 60.0,
             (a.waited + (a.st == S_QUEUE ? (float)(now - a.tJoin) : 0.0f)) / 60.0);
    lines.push_back(b);
    return true;
}

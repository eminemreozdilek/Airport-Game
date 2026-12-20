// sim_pax.cpp - every passenger inside the terminals.
// A departing passenger comes in at an entrance, checks in (desk of the flight, self check-in or
// not at all), takes the shortest way to the gate - whatever checkpoints lie on that way are passed
// by standing in their line - sits down near the gate, and when the gate opens lines up at the gate
// desk. An arriving passenger steps in at the gate, waits at the baggage belt and leaves through an
// entrance door. Where to walk comes from the navigation grid (termnav.h); nothing here knows the
// layout of a terminal.
#include "landside.h"
#include "sim.h"
#include "table.h"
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
enum { S_PENDING, S_GO, S_PATH, S_QUEUE, S_SERVE, S_WAIT, S_LINK, S_SEATED, S_STANDING, S_BELT, S_STUCK, S_RIDE, S_VISIT };
// what the passenger wants next
enum { G_CHECKIN, G_BAGDROP, G_LOUNGE, G_BOARD, G_BELT, G_EXIT, G_VISIT };
// what is at the end of the field being followed
enum { AR_PORTAL, AR_QUEUE, AR_LOUNGE, AR_BELT, AR_DOOR, AR_CONN, AR_PLACE };
// what happens at the end of a short walk or a wait
enum { AF_NEXT, AF_RESUME, AF_SERVE, AF_ASIDE, AF_ASIDE2, AF_SIT, AF_STAND, AF_BELT, AF_REMOVE, AF_GATE, AF_PLACE, AF_AWAY };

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
    int crowdQ = -1;             // the line whose end they crowd at, and where (from its last point)
    Vec2 crowd;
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
    // what they would like to do while they wait (bits: PlaceKind), where they are doing it
    unsigned wish = 0, want0 = 0;
    int place = -1, spot = -1, visits = 0, carry = 0;
    int placeKey = 0;            // the same place by its object: it outlives an edit (and a saved game)
    // how they come and go: a car park or station (the id of its free zone, -1 = by car at the door), and the stop there
    int land = -1, landLane = 0;
    bool landSet = false;
    float landWalk = 0;          // metres on foot
    bool bagIn = false, noSeat = false, told = false;
    int bagNo = 0;               // arriving: the number of their bag on the belt
    double tBelt = 0;            // ... and since when they wait for it
    float bagWait = -1;
};

struct PaxWorld {
    struct QRt {
        std::vector<int> line;       // passengers, the first is next
        int heading = 0;             // passengers on their way to this line
        std::vector<int> flights;    // check-in: the flights it takes
        // how long people waited here: this hour [0] and the hour before [1]
        double deadSince = -1;       // people wait here and nobody serves them, since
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
        int ver = 0;                 // the build of the walking grid all of this was made from
        // which object each desk position and seat belongs to: (item, number). It outlives an edit too.
        std::vector<std::pair<int, int>> svcKey, seatKey;
        std::vector<int> beltItem;
        std::vector<std::vector<int>> qSvc;   // per line: the positions it leads to (NavQueue::services)
        std::vector<QRt> q;
        std::vector<int> busy;       // per service: the passenger there, -1 = free
        std::vector<char> staffed;
        std::vector<int> seatBy;
        std::vector<std::vector<int>> gateSeats, gateQueues;
        std::vector<char> gateStaff;
        std::vector<std::vector<int>> beltUse;
        std::vector<int> beltField;  // two per belt: one for each long side
        std::vector<float> pen, penNoE;
        std::vector<float> penB, penNoEB;   // ... for who still has to show a passport: a customs check in the border is no way over it
        std::vector<char> overBorder;       // per portal: a customs check that stands in the border of an international zone
        std::vector<int> ciQueues, kioskQueues, dropQueues;
        // where people go while they wait: shops, cafes, WCs, machines. One spot for each person.
        struct Place {
            int kind = 0, floor = 0, field = -1, used = 0;
            int key = 0;             // of its room or object
            PaxZone zone = PaxZone::Free;
            bool seat = false;
            Vec2 at;                 // just inside its door, or in front of it
            std::vector<Vec2> pos;
            std::vector<float> rot;
            std::vector<int> by;     // who is there (or on the way), -1 = free
        };
        std::vector<Place> places;
        std::vector<signed char> gateOk;    // per gate: is it one passengers can board through (PaxOps::gateUsable)? -1 = not looked at yet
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
    // Can passengers board through this gate: is there a way to it from a door (or an airside connector),
    // and a gate desk they reach there?
    static bool gateUsable(TermRt& T, int item) {
        TermNav& nav = *T.nav;
        int gi = gateIndex(T, item);
        if (gi < 0) return false;
        if (T.gateOk.size() != nav.gates.size()) T.gateOk.assign(nav.gates.size(), -1);
        signed char& ok = T.gateOk[gi];
        if (ok >= 0) return ok == 1;
        ok = 0;
        int rg = nav.regionAt(nav.gates[gi].floor, nav.gates[gi].lounge);
        if (rg < 0) return false;
        bool way = false, desk = false;
        for (auto& d : nav.doors) if (!way) way = nav.reach(nav.regionAt(d.floor, d.inside), rg);
        for (auto& c : nav.conns) if (!way) way = nav.reach(nav.regionAt(c.floor, c.at), rg);
        for (int qi : T.gateQueues[gi]) if (!desk) desk = nav.reach(rg, nav.regionAt(nav.queues[qi].floor, nav.queues[qi].join));
        ok = way && desk ? 1 : 0;
        return ok == 1;
    }
    static int queueField(TermRt& T, int qi) {
        NavQueue& Q = T.nav->queues[qi];
        if (Q.field < 0) Q.field = T.nav->field(Q.floor, Q.join);
        return Q.field;
    }
    // How many of the positions a line leads to are open (somebody works there, or it is a machine).
    static int openAt(const TermRt& T, int qi) {
        int n = 0;
        for (int s : T.nav->queues[qi].services) if (T.staffed[s]) n++;
        return n;
    }
    // Metres worth of waiting in a line right now (what it adds to the length of a way). A line whose
    // desks are all closed is only taken when there is no other.
    static float queueWait(const TermRt& T, int qi) {
        const NavQueue& Q = T.nav->queues[qi];
        float cyc = svcTime(Q.kind) + 3.5f + (Q.kind == SV_SECURITY ? 0.0f : 0.1f * svcExtra(Q.kind));
        int open = openAt(T, qi);
        float desks = (float)std::max<size_t>(1, open ? (size_t)open : Q.services.size());
        return (float)(T.q[qi].line.size() + T.q[qi].heading) * cyc / desks * 1.3f + (open ? 0.0f : 3000.0f);
    }
    static bool hasCheckedIn(const Pax& a) { return a.checked || a.online || a.goal == G_LOUNGE || a.goal == G_BOARD || a.goal == G_VISIT; }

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
            T.ver = T.nav->version;
            TermNav& nav = *T.nav;
            std::map<int, int> nth;
            for (auto& sv : nav.services) T.svcKey.push_back({sv.item, nth[sv.item]++});
            nth.clear();
            for (auto& st : nav.seats) T.seatKey.push_back({st.item, nth[st.item]++});
            for (auto& b : nav.belts) T.beltItem.push_back(b.item);
            for (auto& q : nav.queues) T.qSvc.push_back(q.services);
            T.q.resize(nav.queues.size());
            T.busy.assign(nav.services.size(), -1);
            T.staffed.assign(nav.services.size(), 0);
            T.seatBy.assign(nav.seats.size(), -1);
            T.pen.assign(nav.portals.size(), 0);
            T.penNoE.assign(nav.portals.size(), 0);
            T.penB = T.penNoEB = T.pen;
            T.overBorder.assign(nav.portals.size(), 0);
            for (size_t k = 0; k < nav.portals.size(); k++) {
                const NavPortal& o = nav.portals[k];
                if (o.queue < 0 || nav.queues[o.queue].kind != SV_CUSTOMS || o.regIn < 0 || o.regOut < 0) continue;
                const int b = 1 << (int)PaxZone::Intl;
                T.overBorder[k] = (nav.regZones[o.regIn] & b) != (nav.regZones[o.regOut] & b);
            }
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
            buildPlaces(T, t);
            W.terms.push_back(std::move(T));
        }
    }

    static PaxZone zoneOf(const TermNav& nav, int floor, Vec2 p) {
        if (floor < 0 || floor >= (int)nav.floors.size()) return PaxZone::Free;
        const NavFloor& fl = nav.floors[floor];
        int c = fl.cellAt(p);
        return c >= 0 && c < (int)fl.zone.size() ? (PaxZone)fl.zone[c] : PaxZone::Free;
    }
    // The rooms with a use and the machines, with a spot for everybody who fits in.
    void buildPlaces(TermRt& T, const PolyArea& t) {
        TermNav& nav = *T.nav;
        auto finish = [&](TermRt::Place& p) {
            for (size_t i = p.pos.size(); i-- > 0;)   // (only where people can stand)
                if (nav.regionAt(p.floor, nav.freeNear(p.floor, p.pos[i], 1.5f)) < 0) { p.pos.erase(p.pos.begin() + i); p.rot.erase(p.rot.begin() + i); }
            p.at = nav.freeNear(p.floor, p.at, 4);
            if (p.pos.empty() || nav.regionAt(p.floor, p.at) < 0) return;
            p.by.assign(p.pos.size(), -1);
            p.zone = zoneOf(nav, p.floor, p.at);
            T.places.push_back(std::move(p));
        };
        std::vector<NavThing> things;
        for (size_t ri = 0; ri < nav.rooms.size(); ri++) {
            const NavRoom& r = nav.rooms[ri];
            if (!r.closed || !r.doors || !r.problem.empty()) continue;
            TermRt::Place p;
            switch (r.type) {
                case TZoneType::WC: p.kind = PL_WC; break;
                case TZoneType::Cafe: p.kind = PL_CAFE; break;
                case TZoneType::Restaurant: p.kind = PL_RESTAURANT; break;
                case TZoneType::Shop: p.kind = PL_SHOP; break;
                case TZoneType::DutyFree: p.kind = PL_DUTYFREE; break;
                case TZoneType::Lounge: p.kind = PL_LOUNGE; break;
                default: continue;
            }
            p.floor = r.floor;
            p.key = r.zone * 2 + 1;
            Vec2 in = r.centre - r.door;
            p.at = r.door + normalize(in) * std::min(2.5f, len(in));
            if (const NavRoom* q = nav.roomAt(r.floor, p.at); !q || q->zone != r.zone) p.at = r.centre;
            p.seat = p.kind == PL_CAFE || p.kind == PL_RESTAURANT || p.kind == PL_LOUNGE;
            auto put = [&](Vec2 q, float rot) { p.pos.push_back(q); p.rot.push_back(rot); };
            nav.furniture((int)ri, things);
            for (auto& n : things) {
                if (n.kind == 0)
                    for (int q = 0; q < 4; q++) { float a = tableTurn(n.seed) + q * kPi * 0.5f; put(n.p + dirOf(a) * 0.85f, a + kPi); }
                else if (n.kind == 1)
                    for (float sg : {-1.0f, 1.0f}) for (float u : {-0.7f, 0.1f, 0.8f}) put(n.p + Vec2{u, sg * 0.75f}, -sg * kPi * 0.5f);
                else if (n.kind == 2) put(n.p + Vec2{0.25f, 0}, 0);
                else if (n.kind == 5 && !p.seat) for (float u : {-0.8f, 0.0f}) put(n.p + Vec2{u, 0.8f}, -kPi * 0.5f);
            }
            if (p.pos.empty()) {   // a small room: they stand about in it
                p.seat = false;
                for (size_t k = 0; k < r.cells.size(); k += 3) put(nav.floors[r.floor].centre(r.cells[k]), (float)(k % 7));
            }
            finish(p);
        }
        for (size_t fi = 0; fi < t.floors.size() && fi < nav.floors.size(); fi++)
            for (auto& it : t.floors[fi].items) {
                TermRt::Place p;
                int n = 1;
                switch (it.type) {
                    case ItemType::Vending: p.kind = PL_VENDING; n = 2; break;
                    case ItemType::Water: p.kind = PL_WATER; break;
                    case ItemType::ATM: case ItemType::Exchange: p.kind = PL_MONEY; n = 2; break;
                    case ItemType::CarRental: p.kind = PL_RENTAL; n = 3; break;
                    case ItemType::Cafe: case ItemType::Bar: p.kind = PL_CAFE; n = 10; break;        // (objects of older designs: people stand in front)
                    case ItemType::Restaurant: p.kind = PL_RESTAURANT; n = 12; break;
                    case ItemType::Shop: case ItemType::Pharmacy: p.kind = PL_SHOP; n = 10; break;
                    case ItemType::DutyFree: p.kind = PL_DUTYFREE; n = 14; break;
                    case ItemType::WC: p.kind = PL_WC; n = 6; break;
                    default: continue;
                }
                float w, d;
                itemSize(it, w, d);
                p.floor = (int)fi;
                p.key = it.id * 2;
                p.at = it.at(d * 0.5f + 1.0f, 0);
                for (int k = 0; k < n; k++) {
                    bool row = w >= 3;
                    float v = row ? -w * 0.4f + w * 0.8f * ((k % 5) + 0.5f) / 5 : (k % 2 ? 0.45f : 0.0f);
                    p.pos.push_back(it.at(d * 0.5f + 0.6f + (row ? (k / 5) * 0.9f : (k % 2) * 0.9f), v));
                    p.rot.push_back(it.rot + kPi);
                }
                finish(p);
            }
    }

    // The terminals were edited while the airport runs. Whoever stands in a line, sits or is being
    // served stays right there as long as that desk, seat or line is still where it was - an edit
    // somewhere in the building does not stir everybody up. The others step to the nearest place they
    // can stand and decide again where to go; who has none is put back (rescue). Nobody loses what is
    // done (checked in, screened, stamped). Who was in a terminal that is gone is gone with it.
    void rehome() {
        std::vector<TermRt> was;
        std::vector<Pax> old;
        was.swap(W.terms);
        old.swap(W.pax);
        reset();
        auto newIndex = [&](int t) {
            if (t < 0 || t >= (int)was.size()) return -1;
            for (size_t k = 0; k < W.terms.size(); k++) if (W.terms[k].id == was[t].id) return (int)k;
            return -1;
        };
        auto find = [](const std::vector<std::pair<int, int>>& v, std::pair<int, int> k) {
            for (size_t i = 0; i < v.size(); i++) if (v[i] == k) return (int)i;
            return -1;
        };
        // the same belt by its object
        auto newBelt = [&](int lt, int b, int nlt) {
            if (b < 0 || lt < 0 || lt >= (int)was.size() || b >= (int)was[lt].beltItem.size() || nlt < 0) return -1;
            for (size_t i = 0; i < W.terms[nlt].beltItem.size(); i++) if (W.terms[nlt].beltItem[i] == was[lt].beltItem[b]) return (int)i;
            return -1;
        };
        // the line that leads to one of the desks the old line led to (its first position that is still there)
        std::vector<std::vector<int>> lineNow(was.size());
        for (size_t t = 0; t < was.size(); t++) {
            int nt = newIndex((int)t);
            lineNow[t].assign(was[t].q.size(), -1);
            if (nt < 0) continue;
            for (size_t qi = 0; qi < was[t].q.size(); qi++)
                for (size_t k = 0; k < was[t].qSvc[qi].size() && lineNow[t][qi] < 0; k++) {
                    int sv = find(W.terms[nt].svcKey, was[t].svcKey[was[t].qSvc[qi][k]]);
                    if (sv >= 0) lineNow[t][qi] = W.terms[nt].nav->services[sv].queue;
                }
        }
        // the desks and their lines are what they were (nothing was built there, or a saved game is
        // loaded): every flight keeps its check-in desks
        bool sameDesks = was.size() == W.terms.size();
        for (size_t t = 0; t < was.size() && sameDesks; t++)
            sameDesks = was[t].id == W.terms[t].id && was[t].svcKey == W.terms[t].svcKey && was[t].qSvc == W.terms[t].qSvc && was[t].q.size() == W.terms[t].q.size();
        if (sameDesks)
            for (size_t t = 0; t < was.size(); t++)
                for (size_t q = 0; q < was[t].q.size(); q++) W.terms[t].q[q].flights = was[t].q[q].flights;
        std::vector<int> oldLand(S.flights.size(), -1);
        for (size_t fi = 0; fi < S.flights.size(); fi++) {
            Flight& f = S.flights[fi];
            int ol = oldLand[fi] = f.landTerm;
            f.gateTerm = newIndex(f.gateTerm);
            f.landTerm = newIndex(f.landTerm);
            if (f.gateTerm < 0) f.gateItem = f.arrGate = -1;
            std::vector<int> desks;
            desks.swap(f.desks);
            bool gone = f.ph == Phase::Done || f.ph == Phase::Cancelled;
            if (!gone && f.ph <= Phase::PushWait) S.paxGate(f);
            f.belt = newBelt(ol, f.belt, f.landTerm);   // -1: chosen again
            if (sameDesks && f.landTerm == ol) {
                for (int q : desks) if (ol >= 0 && q >= 0 && q < (int)W.terms[ol].q.size()) f.desks.push_back(q);
            } else if (f.ciOpen && !f.ciDone) assignDesks(f);
        }
        std::vector<int> now(old.size(), -1);       // where each of them is in the new list
        std::vector<char> settled(old.size(), 0);   // stays as it is: nothing to decide
        for (size_t oi = 0; oi < old.size(); oi++) {
            const Pax& o = old[oi];
            if (!o.alive) continue;
            Flight* f = flight(o.flight);
            int nt = newIndex(o.term);
            if (o.st == S_RIDE) nt = newIndex(o.dest);   // riding over: they arrive
            if (o.st == S_PENDING && f && f->landTerm >= 0) nt = f->landTerm;   // not here yet: they come to the flight's terminal
            TermNav* nav = nt >= 0 ? W.terms[nt].nav : nullptr;
            if (!nav || nav->floors.empty()) {
                if (o.dep && f && !o.missed) miss(*f, o);
                continue;
            }
            TermRt& T = W.terms[nt];
            const TermRt& O = was[o.term];
            Pax a = o;
            a.term = (short)nt;
            a.why = -1;
            a.stuckSince = -1;
            a.belt = f ? newBelt(oldLand[f - S.flights.data()], o.belt, f->landTerm) : -1;
            if (a.st == S_PENDING) { now[oi] = add(a); settled[oi] = 1; continue; }
            a.place = a.spot = -1;
            if (a.goal == G_VISIT) {   // in the shop or the cafe, or on the way there: it goes on, when there still is a place for them
                a.goal = a.dep && !a.missed ? G_LOUNGE : G_EXIT;
                for (size_t k = 0; k < T.places.size() && a.place < 0; k++)
                    if (T.places[k].key == o.placeKey && T.places[k].used < (int)T.places[k].pos.size()) a.place = (int)k;
                if (a.place >= 0) {
                    TermRt::Place& p = T.places[a.place];
                    const int cap = (int)p.pos.size();
                    int sp = o.spot >= 0 && o.spot < cap ? o.spot : (int)(a.seed % (unsigned)cap);
                    for (int q = 0; q < cap && p.by[sp] >= 0; q++) sp = (sp + 1) % cap;
                    if (p.field < 0) p.field = nav->field(p.floor, p.at);
                    a.spot = sp;
                    a.goal = G_VISIT;
                    if (o.st == S_VISIT) { a.floor = (short)p.floor; a.pos = p.pos[sp]; a.rot = p.rot[sp]; }
                    const int i = now[oi] = add(a);
                    p.by[sp] = i;
                    p.used++;
                    settled[oi] = 1;
                    Pax& n = W.pax[i];
                    n.svc = n.queue = n.hq = n.tq = n.seat = n.slot = -1;
                    n.hasWp = false;
                    n.path.clear();
                    n.pi = 0;
                    if (o.st == S_VISIT) { n.st = S_VISIT; n.seated = p.seat; continue; }
                    if (o.st == S_LINK) { n.floor = (short)o.lfloor; n.pos = o.lb; }
                    n.hidden = n.seated = n.doorWalk = false;
                    n.pos = nav->freeNear(n.floor, n.pos, 6);
                    route(n, p.field, AR_PLACE);
                    if (n.st == S_STUCK) { leavePlace(n, i); n.goal = n.dep ? G_LOUNGE : G_EXIT; n.st = S_GO; settled[oi] = 0; }
                    continue;
                }
            }
            if (a.doorWalk && (a.after == AF_REMOVE || a.after == AF_AWAY)) {   // on the way out of the door: out they go
                if (a.dep && f && !a.missed) miss(*f, a);
                continue;
            }
            if (a.st == S_LINK || a.st == S_RIDE) { a.floor = (short)a.lfloor; a.pos = a.lb; }
            a.connAt = a.connTo = -1;
            a.dest = -1;
            a.field = a.goalField = a.portal = a.queue = a.svc = a.hq = a.tq = a.lastSvc = -1;
            a.seat = a.slot = a.door = a.crowdQ = -1;
            a.path.clear();
            a.pi = 0;
            a.hasWp = a.seated = a.hidden = a.doorWalk = false;
            a.st = S_GO;
            if (a.floor >= (int)nav->floors.size()) a.floor = (short)(nav->floors.size() - 1);
            int i = now[oi] = add(a);
            // being served, or stepping up to the desk: that is done
            if (o.svc >= 0 && (o.st == S_SERVE || (o.st == S_PATH && o.after == AF_SERVE))) {
                int sv = find(T.svcKey, O.svcKey[o.svc]);
                if (sv >= 0) { W.pax[i].svc = sv; W.pax[i].extra = false; served(i); settled[oi] = 1; continue; }
            }
            if (o.st == S_PATH && o.after == AF_GATE) { throughGate(i); settled[oi] = 1; continue; }
            Pax& n = W.pax[i];
            // just let go by a checkpoint or a desk: they go on from its far side
            bool leaving = o.st == S_WAIT || (o.st == S_PATH && !o.doorWalk && (o.after == AF_RESUME || o.after == AF_ASIDE || o.after == AF_ASIDE2 || o.after == AF_NEXT));
            if (o.lastSvc >= 0 && leaving) {
                int sv = find(T.svcKey, O.svcKey[o.lastSvc]);
                if (sv >= 0) n.pos = nav->services[sv].exit;
            }
            if (o.st == S_SEATED && o.seat >= 0 && f) {   // their seat, when it is (still) one at their gate
                int st = find(T.seatKey, O.seatKey[o.seat]), gi = f->gateTerm == nt ? gateIndex(T, f->gateItem) : -1;
                if (st >= 0 && gi >= 0 && T.seatBy[st] < 0 && std::find(T.gateSeats[gi].begin(), T.gateSeats[gi].end(), st) != T.gateSeats[gi].end()) {
                    T.seatBy[st] = i;
                    n.seat = st;
                    n.pos = nav->seats[st].pos;
                    n.rot = nav->seats[st].rot;
                    n.seated = true;
                    n.st = S_SEATED;
                    settled[oi] = 1;
                    continue;
                }
            }
            if (o.st == S_STANDING && o.goal == G_LOUNGE && f && f->gateTerm == nt) {   // no seat for them: they stand on where they stood
                int gi = gateIndex(T, f->gateItem);
                if (gi >= 0 && nav->gates[gi].floor == n.floor && dist(n.pos, nav->gates[gi].lounge) < 25 &&
                    nav->regionAt(n.floor, n.pos) >= 0 && nav->regionAt(n.floor, n.pos) == nav->regionAt(n.floor, nav->gates[gi].lounge)) {
                    n.st = S_STANDING;
                    settled[oi] = 1;
                    continue;
                }
            }
            if (o.doorWalk && !nav->doors.empty()) {   // coming in: they are in
                const NavDoor* best = &nav->doors[0];
                for (auto& d : nav->doors) if (dist(d.pos, o.pos) < dist(best->pos, o.pos)) best = &d;
                // still far out, coming from the car park or the station: they walk on along the way they came
                const LandPlace* lp = dist(best->pos, o.pos) > 18 ? landOfPax(n) : nullptr;
                const LandWay* way = nullptr;
                size_t from = 0;
                float bd = 40;
                if (lp)
                    for (auto& w : lp->ways)
                        for (size_t k = 0; k + 1 < w.pts.size() && w.term == nt; k++)
                            if (float q = distPointSeg(o.pos, w.pts[k], w.pts[k + 1]); q < bd) { bd = q; way = &w; from = k; }
                if (way) {
                    for (auto& d : nav->doors) if (d.item == way->item) best = &d;
                    for (size_t k = from + 1; k-- > 0;) n.path.push_back(way->pts[k] + Vec2{n.side, n.side} * 0.5f);
                    n.path.push_back(best->pos);
                    n.path.push_back(best->inside);
                    n.floor = (short)best->floor;
                    n.doorWalk = true;
                    n.st = S_PATH;
                    n.after = AF_NEXT;
                    settled[oi] = 1;
                    continue;
                }
                n.floor = (short)best->floor;
                n.pos = best->inside;
            }
            if (o.st != S_QUEUE) n.pos = nav->freeNear(n.floor, n.pos, 6);
        }
        // the lines, in the order they stood
        for (size_t t = 0; t < was.size(); t++)
            for (size_t qi = 0; qi < was[t].q.size(); qi++) {
                int nq = lineNow[t][qi];
                for (int oi : was[t].q[qi].line) {
                    int i = now[oi];
                    if (i < 0 || !W.pax[i].alive) continue;
                    Pax& n = W.pax[i];
                    TermRt& T = W.terms[n.term];
                    const NavQueue* Q = nq >= 0 ? &T.nav->queues[nq] : nullptr;
                    float qs = old[oi].qs;
                    // (at the end of a full line they stand in a crowd, not on the line)
                    if (!Q || Q->floor != n.floor || dist(n.pos, Q->at(qs)) > (qs > Q->room() ? 14.0f : 6.0f)) {   // the line was moved, or is gone
                        n.pos = T.nav->freeNear(n.floor, n.pos, 6);
                        continue;
                    }
                    T.q[nq].line.push_back(i);
                    n.queue = nq;
                    n.qs = qs;
                    n.goalField = -1;   // (found again when they have been served: resume())
                    n.st = S_QUEUE;
                    settled[oi] = 1;
                }
            }
        for (size_t oi = 0; oi < old.size(); oi++) {
            int i = now[oi];
            if (i < 0 || settled[oi] || !W.pax[i].alive) continue;
            if (standsInside(W.pax[i]) || !rescue(i)) next(i);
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
        leavePlace(a, i);
    }
    void leavePlace(Pax& a, int i) {
        TermRt& T = W.terms[a.term];
        if (a.place >= 0 && a.place < (int)T.places.size()) {
            TermRt::Place& p = T.places[a.place];
            if (a.spot >= 0 && a.spot < (int)p.by.size() && p.by[a.spot] == i) { p.by[a.spot] = -1; p.used--; }
        }
        a.place = a.spot = -1;
    }

    // A booked passenger does not fly: the flight stops counting on them, and it costs the airport
    // (Sim::missedPenalty) - more when they had checked in and were in our hands.
    void miss(Flight& f, const Pax& a) {
        f.paxMissed++;
        if (!hasCheckedIn(a)) f.paxNoShow++;
        S.missedPax++;
    }

    // aboard = through the gate. Anybody else who was booked and goes away has missed the flight: it
    // must never wait for somebody who is not there any more.
    void remove(int i, bool aboard = false) {
        Pax& r = W.pax[i];
        if (!aboard && r.dep && !r.missed) {
            r.missed = true;
            if (Flight* f = flight(r.flight)) if (f->paxInit) miss(*f, r);
        }
        detach(i);
        W.pax[i].alive = false;
        W.pax[i].path.clear();
        W.freeIdx.push_back(i);
    }

    // ------------------------------------------------------------ passengers who are nowhere

    // Inside the walls of their terminal? (Not asked of those on stairs, in a lift, at a door.)
    bool standsInside(const Pax& a) const {
        const TermRt& T = W.terms[a.term];
        if (a.floor < 0 || a.floor >= (int)T.nav->floors.size()) return false;
        const NavFloor& fl = T.nav->floors[a.floor];
        int c = fl.cellAt(a.pos);
        if (c >= 0 && !(fl.flag[c] & NF_WALL)) return true;
        return insideOrOn(a.pos, floorPts(*T.poly, a.floor), 0.6f);
    }
    // Is there a way for this flight's passengers from a door (or, at a satellite, a connector) to the gate?
    bool gateHasWay(const Flight& f) {
        if (f.gateTerm < 0 || f.gateTerm >= (int)W.terms.size()) return false;
        TermRt& T = W.terms[f.gateTerm];
        TermNav& nav = *T.nav;
        int gi = gateIndex(T, f.gateItem);
        if (gi < 0) return false;
        int rg = nav.regionAt(nav.gates[gi].floor, nav.gates[gi].lounge);
        if (rg < 0) return false;
        for (auto& d : nav.doors) if (nav.reach(nav.regionAt(d.floor, d.inside), rg)) return true;
        if (f.landTerm != f.gateTerm)
            for (auto& c : nav.conns) if (nav.reach(nav.regionAt(c.floor, c.at), rg)) return true;
        return false;
    }
    // Puts a passenger back who ended up where nobody can be (outside the walls, inside a new wall):
    // checked in = at the gate, all checks behind them; not checked in yet = at the entrance. One who
    // was on the way out is out. False = there is no such place: they stay stuck, and are told why.
    bool rescue(int i) {
        Pax& a = W.pax[i];
        Flight* f = flight(a.flight);
        if (!a.dep || a.missed || a.goal == G_EXIT || !f) { remove(i); return true; }
        bool in = hasCheckedIn(a);
        int t = in ? f->gateTerm : f->landTerm;
        if (t < 0 || t >= (int)W.terms.size()) return false;
        TermNav& nav = *W.terms[t].nav;
        int fl = -1;
        Vec2 at;
        if (in) {
            int gi = gateIndex(W.terms[t], f->gateItem);
            if (gi < 0 || !gateHasWay(*f)) return false;   // the design leaves the gate without a way: that is to be seen
            fl = nav.gates[gi].floor;
            at = nav.gates[gi].lounge;
        } else if (!nav.doors.empty()) {
            const NavDoor& d = nav.doors[a.seed % nav.doors.size()];
            fl = d.floor;
            at = d.inside;
        }
        if (fl < 0 || nav.regionAt(fl, at) < 0) return false;
        detach(i);
        a.term = (short)t;
        a.floor = (short)fl;
        a.pos = at;
        a.hidden = a.doorWalk = a.hasWp = false;
        a.path.clear();
        a.pi = 0;
        a.stuckSince = -1;
        a.why = -1;
        if (in) { a.screened = a.stamped = true; a.goal = G_LOUNGE; }
        a.st = S_GO;
        S.respawned++;
        next(i);
        return true;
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
    static const std::vector<float>& penOf(const TermRt& T, const Pax& a) {
        return a.intl && !a.stamped ? (a.egate ? T.penB : T.penNoEB) : a.egate ? T.pen : T.penNoE;
    }
    void route(Pax& a, int tf, int arr) {
        TermRt& T = W.terms[a.term];
        TermNav& nav = *T.nav;
        a.goalField = tf;
        a.goalArr = (unsigned char)arr;
        if (nav.regionAt(a.floor, nav.freeNear(a.floor, a.pos, 4)) < 0) {   // stands where nobody can be
            if (rescue((int)(&a - W.pax.data()))) return;
            Vec2 back = nav.freeNear(a.floor, a.pos, 12);
            if (nav.regionAt(a.floor, back) >= 0) { a.pos = back; a.hasWp = false; }
        }
        int first = -1;
        float c = tf >= 0 ? nav.route(a.floor, a.pos, tf, penOf(T, a), first) : 1e9f;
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
        return tf >= 0 ? T.nav->route(a.floor, a.pos, tf, penOf(T, a), first) : 1e9f;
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

    // ------------------------------------------------------------ how they get here and away (landside.h)

    const LandPlace* landOfPax(const Pax& a) const {
        if (a.land < 0) return nullptr;
        for (auto& p : landPlan(*S.ap).places) if (p.id == a.land && p.lay->ok) return &p;
        return nullptr;
    }
    static const LandWay* wayFrom(const LandPlace& p, int term, int door) {
        for (auto& w : p.ways) if (w.term == term && w.item == door) return &w;
        return nullptr;
    }
    // Which car park or station: what is near the door and has room. The rest comes by car and is set down at
    // the door (land -1).
    void pickLand(Pax& a, bool away) {
        static const float pull[FK_KINDS] = {0, 1.5f, 1.8f, 0.9f, 2.0f, 1.8f, 0.7f};
        a.landSet = true;
        a.land = -1;
        const LandPlan& L = landPlan(*S.ap);
        if (L.places.empty()) return;
        float w[64], sum = 0.8f;
        size_t n = std::min<size_t>(64, L.places.size());
        for (size_t k = 0; k < n; k++) {
            const LandPlace& p = L.places[k];
            w[k] = 0;
            float d = 1e9f;
            for (auto& y : p.ways) if (y.term == a.term && y.len < d) d = y.len;
            if (d > 1e8f || !p.lay->ok) continue;
            const LandUse& u = S.landBook(p.id);
            float v = pull[p.kind] * expf(-d / 300.0f);
            if (landCars(p.kind)) {
                // a car has to find a bay; and only somebody who left one here drives away in it
                float full = p.lay->cars > 0 ? (float)(u.cars / p.lay->cars) : 1.0f;
                v *= away ? std::min(1.0f, full * 2.2f) : std::max(0.0f, std::min(1.0f, (0.97f - full) * 3.0f));
            } else if ((away ? u.out : u.in) >= p.lay->perHour) v = 0;
            w[k] = v;
            sum += v;
        }
        float r = hash01(a.seed * 13u + (away ? 71u : 7u)) * sum;
        for (size_t k = 0; k < n; k++) {
            if (r < w[k]) {
                a.land = L.places[k].id;
                a.landLane = (int)(hashU(a.seed * 5u + 77u) % (unsigned)std::max(1, L.places[k].lay->lanes()));
                return;
            }
            r -= w[k];
        }
    }
    // Where they get out of (or into) the train, the bus, the taxi, their car.
    static Vec2 landSpot(const LandPlace& p, const Pax& a) {
        const LandLayout& l = *p.lay;
        unsigned h = hashU(a.seed * 9u + 3u);
        size_t nw = std::max<size_t>(1, l.wait.size());
        if (p.kind == FK_CARPARK && !l.bays.empty()) { const LandSpot& b = l.bays[h % l.bays.size()]; return b.pos - dirOf(b.rot) * 3.2f; }
        if (l.wait.empty() || p.kind == FK_GARAGE) return l.c;
        if (p.kind == FK_BUS) { size_t per = std::max<size_t>(1, nw / std::max<size_t>(1, l.bays.size())); return l.wait[std::min(nw - 1, a.landLane * per + h % per)].pos; }
        if (p.kind == FK_TAXI) return l.wait[h % std::min<size_t>(12, nw)].pos;
        return l.wait[h % nw].pos;
    }
    // The way between the door and the car park or station, as somebody walks it who keeps a little to one side.
    static void landPath(const LandPlace& p, const LandWay& w, const Pax& a, bool away, std::vector<Vec2>& out) {
        std::vector<Vec2> q;
        for (size_t i = 0; i < w.pts.size(); i++) {
            Vec2 d = normalize(w.pts[std::min(i + 1, w.pts.size() - 1)] - w.pts[i ? i - 1 : 0]);
            q.push_back(w.pts[i] + perp(d) * (a.side * 1.1f + (away ? -0.9f : 0.9f)));
        }
        q.push_back(landSpot(p, a));
        if (!away) std::reverse(q.begin(), q.end());
        out.insert(out.end(), q.begin(), q.end());
    }
    // A passenger and the car park or station: a bay is taken or given back, the fee is paid.
    void landCount(const LandPlace& p, bool away) {
        LandUse& u = S.landBook(p.id);
        (away ? u.out : u.in)++;
        u.people++;
        double fee = p.kind == FK_TAXI ? 1.4 : 0.9;
        if (landCars(p.kind)) {
            const double cars = 1 / 1.5;   // (one and a half people a car)
            u.cars = std::max(0.0, std::min((double)p.lay->cars, u.cars + (away ? -cars : cars)));
            fee = away ? (p.kind == FK_GARAGE ? 30.0 : 22.0) * cars : 0;   // paid when it leaves
        }
        u.income += fee;
        if (fee > 0) S.book(L_TRANSPORT, fee);
        S.today().mood.mode[p.kind]++;
    }

    // ------------------------------------------------------------ waiting time: shops, cafes, WCs ...

    static unsigned wishes(unsigned seed, bool dep, bool intl) {
        unsigned w = 0;
        for (int k = 0; k < PL_COUNT; k++) {
            float p = placeDef(k).want;
            if (!dep) p = k == PL_WC ? 0.22f : k == PL_CAFE ? 0.08f : k == PL_SHOP ? 0.04f : k == PL_RENTAL ? p : k == PL_MONEY ? 0.06f : 0.0f;
            else if (k == PL_RENTAL) p = 0;
            else if (k == PL_DUTYFREE && !intl) p *= 0.5f;
            if (hash01(seed * 17u + (unsigned)k * 101u + 9u) < p) w |= 1u << k;
        }
        if ((w >> PL_RESTAURANT & 1) && (w >> PL_CAFE & 1) && seed % 3) w &= ~(1u << PL_CAFE);   // (hardly anybody eats twice)
        return w;
    }
    // When they have to be back at the gate.
    static double callAt(const Flight& f) {
        if (f.brdOpen) return 0;
        return f.tBoardPlan > 0 ? f.tBoardPlan : f.sdt - std::max(1800.0, f.paxOut * 4.0 + 600.0);
    }
    // Time to spare and a wish: off to the nearest place for it on this side of the checkpoints. True = on the way.
    bool wander(int i) {
        Pax& a = W.pax[i];
        if (!a.wish || a.missed || a.place >= 0) return false;
        Flight* f = flight(a.flight);
        TermRt& T = W.terms[a.term];
        TermNav& nav = *T.nav;
        if (T.places.empty()) return false;
        double left = 1500;
        if (a.dep) {
            if (!f || f->gateTerm < 0) return false;
            left = callAt(*f) - S.now;
            if (!a.screened) left -= a.intl ? 2100 : 1500;   // (all of the checks are still to come)
            if (left < 150) return false;
            if (f->gateTerm == a.term) {
                int gi = gateIndex(T, f->gateItem);
                if (gi < 0) return false;
                float c = costTo(a, nav.field(nav.gates[gi].floor, nav.gates[gi].lounge));
                if (c >= 1e8f) return false;
                left -= c / 1.25f;
            } else left -= 900;
            if (left < 150) return false;
        }
        const PaxZone z = zoneOf(nav, a.floor, a.pos);
        std::vector<std::pair<float, int>> near;   // by air; then the way on foot of the first few
        for (size_t k = 0; k < T.places.size(); k++) {
            const TermRt::Place& p = T.places[k];
            if (!(a.wish >> p.kind & 1) || p.zone != z || p.used >= (int)p.pos.size()) continue;
            float d = dist(p.at, a.pos) + (p.floor != a.floor ? 90.0f : 0.0f) + 30.0f * p.used / p.pos.size() + 25.0f * hash01(a.seed + (unsigned)k * 37u);
            near.push_back({p.kind == PL_WC ? d * 0.6f : d, (int)k});
        }
        std::sort(near.begin(), near.end());
        for (size_t q = 0; q < near.size() && q < 3; q++) {
            TermRt::Place& p = T.places[near[q].second];
            if (p.field < 0) p.field = nav.field(p.floor, p.at);
            float c = costTo(a, p.field);
            if (c > 400 || (a.dep && left < 2 * c / 1.25f + placeDef(p.kind).stayMin)) continue;
            int cap = (int)p.pos.size(), spot = (int)(a.seed % (unsigned)cap);
            for (int s = 0; s < cap && p.by[spot] >= 0; s++) spot = (spot + 1) % cap;
            if (p.by[spot] >= 0) continue;
            detach(i);
            p.by[spot] = i;
            p.used++;
            a.place = near[q].second;
            a.spot = spot;
            a.placeKey = p.key;
            a.goal = G_VISIT;
            a.doorWalk = false;
            a.t1 = left - c / 1.25f;   // (the longest they can stay, until they are there)
            route(a, p.field, AR_PLACE);
            return true;
        }
        return false;
    }
    void visitStart(int i) {
        Pax& a = W.pax[i];
        TermRt& T = W.terms[a.term];
        if (a.place < 0 || a.spot < 0) { visitEnd(i, false); return; }
        const TermRt::Place& p = T.places[a.place];
        const PlaceDef& d = placeDef(p.kind);
        double stay = d.stayMin + (d.stayMax - d.stayMin) * hash01(a.seed * 3u + (unsigned)p.kind * 19u);
        if (a.dep) {
            const Flight* f = flight(a.flight);
            double left = f ? callAt(*f) - S.now - 150 : 0;
            stay = std::max((double)d.stayMin, std::min(stay, left));
        }
        a.pos = p.pos[a.spot];
        a.rot = p.rot[a.spot];
        a.seated = p.seat;
        a.t1 = S.now + stay;
        a.st = S_VISIT;
    }
    void visitEnd(int i, bool done) {
        Pax& a = W.pax[i];
        TermRt& T = W.terms[a.term];
        if (a.place >= 0 && a.place < (int)T.places.size()) {
            const TermRt::Place& p = T.places[a.place];
            a.wish &= ~(1u << p.kind);
            if (done) {
                const PlaceDef& d = placeDef(p.kind);
                MoodBook& m = S.today().mood;
                m.visits[p.kind]++;
                // (not everybody who looks round buys something)
                const bool shop = p.kind == PL_SHOP || p.kind == PL_DUTYFREE;
                double spend = d.spend * (0.6 + 0.8 * hash01(a.seed * 7u + (unsigned)p.kind)) * (!shop ? 1.0 : hash01(a.seed * 11u + 5u) < 0.6f ? 1.67 : 0.0);
                if (spend > 0) { m.spent += spend; S.book(L_CONCESSION, spend * kConcession); }
                if (p.kind == PL_CAFE || p.kind == PL_VENDING) a.carry |= 1;
                if (p.kind == PL_RESTAURANT) a.carry &= ~1;
                if (shop && spend > 0) a.carry |= 2;
                if (p.kind != PL_WC && p.kind != PL_WATER && p.kind != PL_MONEY) a.visits++;
            }
        }
        leavePlace(a, i);
        a.seated = false;
        a.goal = a.dep && !a.missed ? G_LOUNGE : G_EXIT;
        a.pos = T.nav->freeNear(a.floor, a.pos, 3);
        a.st = S_GO;
        if (!wander(i)) next(i);
    }

    // ------------------------------------------------------------ what they thought of it

    void opinion(Pax& a, const Flight* f, bool aboard) {
        if (a.told) return;
        a.told = true;
        float by[MR_COUNT] = {}, w = a.waited / 60.0f;
        by[MR_LINES] = w <= 3 ? 5.0f : w <= 9 ? 0.0f : -std::min(30.0f, (w - 9) * 1.3f);
        if (a.dep) {
            float in = (float)(S.now - a.tIn) / 60.0f;
            if (aboard && f) by[MR_LATE] = -std::min(18.0f, std::max(0.0f, (float)(S.now - f->sdt) / 60.0f - 2) * 0.8f);
            if (a.missed) by[MR_MISSED] = -50;
            by[MR_SEAT] = a.noSeat ? -7.0f : 1.0f;
            bool hungry = (a.want0 & ((1u << PL_CAFE) | (1u << PL_RESTAURANT) | (1u << PL_SHOP) | (1u << PL_DUTYFREE))) != 0;
            if (a.visits > 0) by[MR_SHOPS] = 4.0f + 2.0f * std::min(2, a.visits);
            else if (hungry && in > 30) by[MR_SHOPS] = -7;
        } else if (a.bagWait >= 0) by[MR_BAGWAIT] = a.bagWait <= 7 ? 4.0f : a.bagWait <= 12 ? 0.0f : -std::min(20.0f, (a.bagWait - 12) * 1.3f);
        if (a.want0 >> PL_WC & 1) by[MR_WC] = a.wish >> PL_WC & 1 ? (a.dep ? -6.0f : -3.0f) : 2.0f;
        const LandPlace* p = landOfPax(a);
        by[MR_ACCESS] = !p ? -3.0f : p->kind == FK_METRO || p->kind == FK_TRAIN ? 7.0f : p->kind == FK_GARAGE ? 6.0f : 4.0f;
        if (p && a.landWalk > 280) by[MR_ACCESS] -= 5;
        float v = kMoodBase;
        for (float x : by) v += x;
        S.opinion(v, by);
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
                    if (!a.landSet) pickLand(a, true);
                    const LandPlace* lp = landOfPax(a);
                    for (int pass = lp ? 0 : 1; pass < 2 && best < 0; pass++)
                        for (size_t di = 0; di < nav.doors.size(); di++) {
                            const LandWay* way = pass == 0 ? wayFrom(*lp, a.term, nav.doors[di].item) : nullptr;
                            if (pass == 0 && !way) continue;
                            float c = costTo(a, nav.field(nav.doors[di].floor, nav.doors[di].inside));
                            if (c < 1e8f && way) c += way->len;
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
        a.crowdQ = -1;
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
                const float room = Q.room();
                for (size_t k = 0; k < line.size(); k++) {
                    Pax& a = W.pax[line[k]];
                    float want = (float)k * kQueuePitch;   // up with the line, or (just come) back along it to its end
                    a.qs = a.qs > want ? std::max(want, a.qs - 1.2f * dt) : std::min(want, a.qs + 1.5f * dt);
                    Vec2 P = Q.at(a.qs);
                    if (a.qs > room + 0.5f) {   // no floor left for a line this long: they crowd together at its end
                        if (a.crowdQ != (int)qi) {   // (worked out once, when they get there)
                            float ang = hash01(a.seed + 51u) * 2 * kPi, r = std::min(8.0f, 0.45f * sqrtf((want - room) / kQueuePitch)) + 0.3f;
                            Vec2 c = P + dirOf(ang) * r;
                            bool ok = T.nav->regionAt(Q.floor, c) >= 0 && T.nav->los(Q.floor, T.nav->freeNear(Q.floor, P, 2), c);
                            a.crowdQ = (int)qi;
                            a.crowd = ok ? dirOf(ang) * r : Vec2{0, 0};
                        }
                        P += a.crowd;
                    }
                    Vec2 d = P - a.pos;
                    float l = len(d), mv = std::min(l, 1.7f * dt);
                    if (l > 1e-3f) a.pos += d * (mv / l);
                    a.walking = mv > 0.3f * dt;
                    a.dist += mv;
                    Vec2 ah = a.qs > 0.6f ? Q.at(a.qs - 0.6f) - P : face;
                    if (len(ah) > 0.05f) a.rot = atan2f(ah.y, ah.x);
                }
            }
    }

    // The bag goes off on the belt behind the desk, to be sorted.
    void bagGiven(Pax& a) {
        if (!a.bags || a.bagIn || a.missed) return;
        a.bagIn = true;
        if (Flight* f = flight(a.flight)) f->bagChk++;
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
                if (T.dropQueues.empty()) bagGiven(a);
                a.goal = a.bags && !T.dropQueues.empty() ? G_BAGDROP : G_LOUNGE;
                a.path.push_back(sv.exit);
                a.after = AF_NEXT;
                break;
            default:
                a.checked = true;
                bagGiven(a);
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
        a.noSeat = seat < 0;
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
            if (f && !a.missed) { miss(*f, a); a.missed = true; }
            a.goal = G_EXIT;
            next(i);
            return;
        }
        // by bus: who is through waits at the door until a bus has room (Sim::updParked sends them out)
        if (!f->busBoard) S.toAircraft(*f);
        opinion(a, f, true);
        f->paxGate++;
        f->tThrough = S.now;
        if (!a.screened) { S.secBreaches++; S.book(L_PEN_BREACH, kBreachFine); }
        if (a.intl && !a.stamped) S.borderBreaches++;
        remove(i, true);
    }

    void finished(int i) {
        Pax& a = W.pax[i];
        TermRt& T = W.terms[a.term];
        TermNav& nav = *T.nav;
        switch (a.after) {
            case AF_NEXT:
                a.doorWalk = false;
                if (a.goal != G_LOUNGE || !wander(i)) next(i);
                break;
            case AF_RESUME:   // on to where they were going (after an edit of the terminal: decided again)
                if ((a.goal == G_LOUNGE || (a.goal == G_EXIT && !a.dep)) && wander(i)) break;
                if (a.goalField >= 0) route(a, a.goalField, a.goalArr);
                else next(i);
                break;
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
            case AF_PLACE: visitStart(i); break;
            case AF_AWAY: {   // at the car park or the station: by car straight away, else with the next bus or train
                const LandPlace* p = landOfPax(a);
                a.after = AF_REMOVE;
                if (!p) { finished(i); break; }
                a.st = S_WAIT;
                a.t1 = landCars(p->kind) ? S.now + 8 : p->kind == FK_TAXI ? S.now + 20 + 70 * hash01(a.seed + 61u) : p->kind == FK_METRO ? S.now
                     : landDeparture(*p->lay, p->id, a.landLane, S.now + 15) - 12 * hash01(a.seed + 62u);
                if (landStation(p->kind) && !p->lay->wait.empty()) a.rot = p->lay->wait[0].rot;
                break;
            }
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
            case AR_LOUNGE: if (!wander(i)) settle(i); break;
            case AR_PLACE: {
                if (a.place < 0 || a.place >= (int)T.places.size() || a.spot < 0) { visitEnd(i, false); break; }
                Vec2 q = T.places[a.place].pos[a.spot];
                walkTo(a, nav.freeNear(a.floor, q, 2), AF_PLACE, &q);
                break;
            }
            case AR_BELT: toBelt(i); break;
            default: {
                const NavDoor& d = nav.doors[a.door];
                Vec2 sd = perp(d.out) * ((hash01(a.seed + 9u) - 0.5f) * 3.0f);
                a.path.clear();
                a.path.push_back(d.pos + sd * 0.6f);
                if (d.floor == 0) a.path.push_back(d.kerb + sd * 2.0f);
                a.after = AF_REMOVE;
                {
                    const LandPlace* lp = landOfPax(a);
                    const LandWay* way = lp && d.floor == 0 ? wayFrom(*lp, a.term, d.item) : nullptr;
                    if (!way) a.land = -1;
                    a.landWalk = way ? way->len : 0;
                    opinion(a, flight(a.flight), false);
                    if (way) {
                        landPath(*lp, *way, a, true, a.path);
                        a.after = AF_AWAY;
                        landCount(*lp, true);
                    } else S.today().mood.mode[0]++;
                }
                a.pi = 0;
                a.doorWalk = true;
                a.st = S_PATH;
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
        const LandPlace* lp = landOfPax(a);
        if (lp && landCars(lp->kind) && S.landBook(lp->id).cars > lp->lay->cars - 1) lp = nullptr;             // it has filled up meanwhile
        if (lp && !landCars(lp->kind) && S.landBook(lp->id).in >= lp->lay->perHour * 1.3f) lp = nullptr;       // nobody else got on
        if (r < 0.25f || (!desk && !kiosk)) a.goal = G_LOUNGE;
        else if (kiosk && (r < 0.45f || !desk)) { a.goal = G_CHECKIN; a.kiosk = true; }
        else {
            a.goal = G_CHECKIN;
            if (kiosk && r < 0.9f) {   // a long line at the desks and a free machine: most people take the machine
                auto shortest = [&](const std::vector<int>& qs) { float w = 1e9f; for (int q : qs) w = std::min(w, queueWait(T, q)); return w; };
                float d = shortest(f->desks);
                if (d > 250 && shortest(T.kioskQueues) < d * 0.6f) a.kiosk = true;
            }
        }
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
        for (int pass = lp ? 0 : 1; pass < 2 && best < 0; pass++)
            for (size_t di = 0; di < nav.doors.size(); di++) {
                int first;
                const LandWay* way = pass == 0 ? wayFrom(*lp, a.term, nav.doors[di].item) : nullptr;
                if (pass == 0 && !way) continue;
                float c = (tf >= 0 ? nav.route(nav.doors[di].floor, nav.doors[di].inside, tf, T.pen, first) : 0.0f) + 25.0f * hash01(a.seed + (unsigned)di * 77u);
                if (way) c += way->len;
                if (c < bc) { bc = c; best = (int)di; }
            }
        if (best < 0) best = (int)(a.seed % nav.doors.size());   // no way in from any door: they stand there
        const NavDoor& d = nav.doors[best];
        Vec2 sd = perp(d.out) * ((hash01(a.seed + 9u) - 0.5f) * 3.0f);
        a.floor = (short)d.floor;
        a.path.clear();
        const LandWay* way = lp && d.floor == 0 ? wayFrom(*lp, a.term, d.item) : nullptr;
        a.landWalk = way ? way->len : 0;
        if (!way) { a.land = -1; S.today().mood.mode[0]++; }
        else landCount(*lp, false);
        if (way) {
            landPath(*lp, *way, a, false, a.path);
            a.pos = a.path.front();
            a.path.push_back(d.kerb + sd * 2.0f);
            a.path.push_back(d.pos + sd * 0.6f);
        } else if (d.floor == 0) { a.pos = d.kerb + sd * 2.0f; a.path.push_back(d.pos + sd * 0.6f); }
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
        a.wish = a.want0 = wishes(a.seed, dep, a.intl);
        return a;
    }

    // The passengers booked on a departure. Those who would already have come by now are at the gate.
    void create(Flight& f) {
        TermRt& T = W.terms[f.gateTerm];
        TermNav& nav = *T.nav;
        int gi = gateIndex(T, f.gateItem);
        f.paxInit = true;
        f.paxDep = f.paxOut;
        f.paxGate = f.paxMissed = f.paxNoShow = 0;
        if (gi < 0) return;
        const NavGate& g = nav.gates[gi];
        if (f.landTerm < 0 || W.terms[f.landTerm].nav->doors.empty()) {
            f.paxMissed = f.paxNoShow = f.paxDep;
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
            // between the opening of check-in and a quarter of an hour before it closes, most of them about in the
            // middle; for an international flight people come earlier
            float u = 0.5f * (hash01(a.seed + 40u) + hash01(a.seed + 41u));
            double first = S.opt[OT_CIOPEN] - 4.0, last = std::min(first - 10.0, S.opt[OT_CICLOSE] + 15.0);
            a.t0 = f.sdt - std::min(first, last + (first - last) * u + (a.intl ? 14.0 : 0.0)) * 60.0;
            if (a.t0 >= S.now) {   // with what they come: the bus or the train before that time
                pickLand(a, false);
                if (const LandPlace* p = landOfPax(a); p && landStation(p->kind)) {
                    double at = landArrival(*p->lay, p->id, a.landLane, a.t0) + 6 + 34 * hash01(a.seed + 43u);
                    if (at > S.now) a.t0 = at;
                }
            }
            if (a.t0 < S.now) {   // already here: sitting at the gate (or standing, when every seat is taken)
                a.term = (short)f.gateTerm;
                a.floor = (short)g.floor;
                a.screened = a.stamped = a.checked = true;
                a.wish = a.want0 = 0;   // (they have been everywhere they wanted to go)
                a.bags = hash01(a.seed * 5u + 3u) < 0.5f;
                if (a.bags) { a.bagIn = true; f.bagChk++; f.bagSort += 1; }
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
        if (a.bags) a.bagNo = 1 + (int)(hash01(a.seed + 91u) * std::max(1.0f, f.paxIn * 0.7f - 1));
        a.st = S_GO;
        const unsigned all = a.wish;
        a.wish &= 1u << PL_WC;   // (that first of all; the rest when they have their bags)
        const int i = add(a);
        const bool off = W.pax[i].goal == G_EXIT && wander(i);
        W.pax[i].wish = all;
        if (!off) next(i);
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
                case S_VISIT:
                    if (S.now >= a.t1) { visitEnd(i, true); again = true; }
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
                        if (!a.dep && a.goal == G_EXIT && wander(i)) {}
                        else if (a.goalField >= 0) route(a, a.goalField, a.goalArr);
                        else next(i);   // (the gate has changed meanwhile)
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
                    if (a.tBelt <= 0) a.tBelt = S.now;
                    if (!f || f->ph > Phase::PushWait || (f->bagsOut && f->beltOut >= a.bagNo)) {   // there it is
                        a.bagWait = (float)(S.now - a.tBelt) / 60.0f;
                        MoodBook& m = S.today().mood;
                        m.bagWait += a.bagWait;
                        m.bagWaits++;
                        m.bagsIn++;
                        detach(i);
                        a.goal = G_EXIT;
                        if (!wander(i)) next(i);
                        again = true;
                    }
                    break;
                }
                case S_STUCK:
                    if (a.stuckSince >= 0 && S.now - a.stuckSince > 900) { S.trapped++; remove(i); break; }
                    if (S.now < a.t1) break;
                    // a way from the door to the gate is there, only not from where this one stands: back to the gate
                    if (S.now - a.stuckSince > 30 && a.dep && a.goal != G_EXIT) {
                        Flight* f = flight(a.flight);
                        if (f && gateHasWay(*f) && rescue(i)) { again = a.alive; break; }
                    }
                    next(i);
                    again = a.st != S_STUCK;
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

    // At the gate: sitting or standing there, or in the line at its desk.
    static bool atGate(const Pax& a) {
        if (a.st == S_STUCK) return false;
        return a.goal == G_BOARD || a.st == S_SEATED || a.st == S_STANDING || (a.st == S_PATH && (a.after == AF_SIT || a.after == AF_STAND));
    }

    // The flight does not wait any longer for some of its passengers: they are left behind.
    enum { CUT_UNCHECKED, CUT_AWAY, CUT_ALL };   // those who have not checked in / who are not at the gate / everybody not aboard
    void cut(Flight& f, int who) {
        int n = 0;
        for (size_t i = 0; i < W.pax.size(); i++) {
            Pax& a = W.pax[i];
            if (!a.alive || !a.dep || a.flight != f.id || a.missed) continue;
            if (who == CUT_UNCHECKED && hasCheckedIn(a) && a.st != S_PENDING) continue;
            if (who == CUT_AWAY && atGate(a)) continue;
            miss(f, a);
            a.missed = true;
            n++;
            if (a.st == S_PENDING) { remove((int)i); continue; }
            if (a.st == S_LINK || a.st == S_RIDE || a.st == S_SERVE || (a.st == S_PATH && a.after != AF_SIT && a.after != AF_STAND)) { a.goal = G_EXIT; continue; }   // they turn round at the next decision
            detach((int)i);
            a.goal = G_EXIT;
            next((int)i);
        }
        if (who == CUT_ALL) {   // whatever happened to them: nobody is left to wait for
            int rest = f.paxDep - f.paxGate - f.paxMissed;
            if (rest > 0) { f.paxMissed += rest; S.missedPax += rest; n += rest; }
        }
        if (n > 0) {
            char b[180];
            snprintf(b, sizeof b, "LEFT %d PASSENGER%s BEHIND (%d NOT CHECKED IN, %d CHECKED IN BUT NOT AT THE GATE): PENALTY %.0f", f.paxMissed, f.paxMissed == 1 ? "" : "S",
                     f.paxNoShow, f.paxMissed - f.paxNoShow, Sim::missedPenalty(f));
            f.note = b;
        }
    }

    // The gate (or the stand) of a flight has changed: its passengers go to the new gate.
    void regate(Flight& f) {
        for (size_t i = 0; i < W.pax.size(); i++) {
            Pax& a = W.pax[i];
            if (!a.alive || !a.dep || a.flight != f.id || a.st == S_PENDING || a.goal == G_EXIT) continue;
            if (a.goal != G_LOUNGE && a.goal != G_BOARD) continue;
            // (on the stairs, at a checkpoint or in its line: they finish that, and go on to the new gate)
            const bool checkpoint = a.st == S_QUEUE && a.queue >= 0 && svcPortal(W.terms[a.term].nav->queues[a.queue].kind);
            if (a.st == S_LINK || a.st == S_RIDE || a.st == S_SERVE || a.st == S_WAIT || checkpoint) { a.goal = G_LOUNGE; a.goalField = -1; continue; }
            if (a.st == S_PATH && a.after != AF_SIT && a.after != AF_STAND) { if (a.after != AF_GATE) { a.goal = G_LOUNGE; a.goalField = -1; } continue; }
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
        // their bags come out on the belt, one after the other; flights that share a belt share its speed
        if (f.bagsOut && f.belt >= 0 && S.now >= f.tBags && f.beltOut < f.paxIn * 0.7f + 2) {
            int share = 1;
            for (auto& o : S.flights) if (o.id != f.id && o.belt == f.belt && o.landTerm == f.landTerm && o.bagsOut && S.now >= o.tBags && o.beltOut < o.paxIn * 0.7f + 2) share++;
            f.beltOut += (f.ac->seats > 250 ? 0.9f : 0.6f) / share;
        }
        if (gone || f.ph > Phase::PushWait) {
            if (f.ciOpen && !f.ciDone) { f.ciDone = true; releaseDesks(f); }
            if (f.paxInit && !f.lastCall) { f.lastCall = true; cut(f, CUT_ALL); }
            return;
        }
        // check-in is open from 90 to 30 minutes before departure (the COO may change both)
        double ciOpen = S.opt[OT_CIOPEN] * 60.0, ciClose = S.opt[OT_CICLOSE] * 60.0;
        if (!f.ciOpen && !f.ciDone && S.now >= f.sdt - ciOpen && S.now < f.sdt - ciClose) { f.ciOpen = true; assignDesks(f); }
        if (f.ciOpen && !f.ciDone && S.now >= f.sdt - ciClose) { f.ciDone = true; releaseDesks(f); }
        if (!f.paxInit && S.now >= f.sdt - std::max(5100.0, ciOpen + 60) && !f.doorsClosed) create(f);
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
            // Somebody stands at its desks - perhaps of another flight that boards here too: nobody is given up
            // because of that (see the last line below).
            if (nq > 0) f.tThrough = S.now;
        }
        // Who has not checked in is not waited for at all: when the doors could close they are left
        // behind. Who has, and is not at the gate, is waited for - ten minutes at most (the COO may make
        // it less). Those at the gate go aboard as long as the line there moves.
        if (f.doorsClosed) { if (!f.lastCall) { f.lastCall = true; cut(f, CUT_ALL); } return; }
        if (!f.brdOpen) return;   // it is not the passengers the flight waits for yet
        if (!f.ciCut && S.now >= f.sdt - 240) { f.ciCut = true; cut(f, CUT_UNCHECKED); }
        double until = S.paxWaitUntil(f);
        if (!f.cutDone && S.now >= until) { f.cutDone = true; cut(f, CUT_AWAY); }
        if (f.cutDone && !f.lastCall && (S.now > std::max(f.tThrough, until) + 120 || S.now > until + 1800)) { f.lastCall = true; cut(f, CUT_ALL); }
    }

    void tick() {
        std::map<int, std::vector<int>> waiting;
        std::map<int, bool> known;
        for (auto& f : S.flights) known[f.id] = true;
        for (size_t i = 0; i < W.pax.size(); i++) {
            Pax& a = W.pax[i];
            if (!a.alive) continue;
            if (a.st != S_PENDING && !a.hidden && !a.doorWalk && a.st != S_LINK && a.st != S_SERVE && !standsInside(a) && rescue((int)i)) continue;
            if (a.st != S_SEATED && a.st != S_STANDING) continue;
            if (!known.count(a.flight)) { detach((int)i); a.goal = G_EXIT; next((int)i); continue; }   // the flight no longer exists
            // (a coffee after all: somebody gets up from his seat and goes)
            if (a.dep && a.goal == G_LOUNGE && a.wish && hash01(a.seed + (unsigned)(long long)S.now * 31u) < (a.st == S_STANDING ? 0.012f : 0.004f) && wander((int)i)) continue;
            if (a.dep && a.goal == G_LOUNGE) waiting[a.flight].push_back((int)i);
        }
        for (TermRt& T : W.terms) {
            TermNav& nav = *T.nav;
            for (size_t p = 0; p < nav.portals.size(); p++) {
                int q = nav.portals[p].queue;
                float w = q >= 0 ? queueWait(T, q) : 0.0f;
                T.pen[p] = w;
                T.penNoE[p] = w + (q >= 0 && nav.queues[q].kind == SV_EGATE ? 1e5f : 0.0f);
                const float border = p < T.overBorder.size() && T.overBorder[p] ? 1e5f : 0.0f;
                T.penB[p] = T.pen[p] + border;
                T.penNoEB[p] = T.penNoE[p] + border;
            }
            std::fill(T.gateStaff.begin(), T.gateStaff.end(), 0);
        }
        for (auto& f : S.flights) flightTick(f, waiting);
        staffUp();
        // a line that has had nobody at its desks for a minute: its people go over to one that is open
        for (TermRt& T : W.terms)
            for (size_t qi = 0; qi < T.q.size(); qi++) {
                PaxWorld::QRt& q = T.q[qi];
                int kind = T.nav->queues[qi].kind;
                if (q.line.empty() || openAt(T, (int)qi) > 0 || kind == SV_GATEDESK) { q.deadSince = -1; continue; }
                if (q.deadSince < 0) { q.deadSince = S.now; continue; }
                if (S.now - q.deadSince < 60) continue;
                q.deadSince = S.now;
                bool other = false;
                for (size_t o = 0; o < T.q.size() && !other; o++)
                    other = o != qi && T.nav->queues[o].kind == kind && T.nav->queues[o].floor == T.nav->queues[qi].floor && openAt(T, (int)o) > 0;
                if (!other) continue;
                std::vector<int> line = q.line;
                for (int i : line) { detach(i); next(i); }
            }
    }

    // Who is at work. Every desk, lane and booth that is wanted gets its people as long as HR has
    // hired enough of them: first the positions that are serving somebody, then one position for
    // every line, then the second ones, and so on. A position without staff stays closed.
    void staffUp() {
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
                // (a line where people stand comes before an empty one)
                bool wanted = sv.queue >= 0 && !T.q[sv.queue].line.empty();
                wants.push_back({T.busy[s] >= 0 ? -1 : wanted ? k : k + 1000, (int)ti, (int)s});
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

    // Once a frame, before anybody moves.
    void sync() {
        // The walking grid was built again without the terminal having changed (edited and undone), or
        // the airport's lists have moved in memory: nothing here may point at the old ones.
        bool same = W.terms.size() == S.ap->terminals.size();
        for (size_t t = 0; t < W.terms.size() && same; t++) {
            W.terms[t].poly = &S.ap->terminals[t];
            TermNav* nav = &navFor(S.ap->terminals[t]);
            if (W.terms[t].id != S.ap->terminals[t].id || nav != W.terms[t].nav || nav->version != W.terms[t].ver) same = false;
        }
        if (!same) rehome();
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

// The passengers in a saved game. They are put back like after an edit of the terminal (rehome): the
// walking grid is built anew from the design, and everybody finds the line, the seat and the desk again
// by the object they belong to.
static void io(Rec& r, Pax& a) {
    r("alive", a.alive); r("flight", a.flight); r("departing", a.dep); r("international", a.intl); r("terminal", a.term); r("floor", a.floor);
    r("pos", a.pos); r("rot", a.rot); r("h", a.h); r("speed", a.speed); r("side", a.side); r("dist", a.dist); r("moved", a.moved); r("delay", a.delay); r("seed", a.seed);
    r("state", a.st); r("goal", a.goal); r("arr", a.arr); r("after", a.after); r("goalArr", a.goalArr);
    r("queue", a.queue); r("service", a.svc); r("lastService", a.lastSvc); r("qs", a.qs); r("crowdQueue", a.crowdQ); r("crowd", a.crowd);
    r("t0", a.t0); r("t1", a.t1); r("seat", a.seat); r("belt", a.belt); r("bside", a.bside);
    r("screened", a.screened); r("stamped", a.stamped); r("bags", a.bags); r("extra", a.extra); r("egate", a.egate); r("kiosk", a.kiosk);
    r("walking", a.walking); r("seated", a.seated); r("hidden", a.hidden); r("doorWalk", a.doorWalk); r("missed", a.missed);
    r("la", a.la); r("lb", a.lb); r("lh0", a.lh0); r("lh1", a.lh1); r("linkKind", a.lkind); r("linkFloor", a.lfloor); r("toTerminal", a.dest);
    r("tIn", a.tIn); r("tJoin", a.tJoin); r("waited", a.waited); r("checkedIn", a.checked); r("online", a.online);
    r("wish", a.wish); r("spot", a.spot); r("placeKey", a.placeKey); r("wanted", a.want0); r("visits", a.visits); r("carry", a.carry); r("land", a.land); r("landLane", a.landLane); r("landSet", a.landSet); r("landWalk", a.landWalk);
    r("bagIn", a.bagIn); r("noSeat", a.noSeat); r("told", a.told); r("bagNo", a.bagNo); r("tBelt", a.tBelt); r("bagWait", a.bagWait);
}
static void io(Rec& r, PaxWorld::TermRt& t) {
    r("id", t.id); r("desks", t.svcKey); r("seats", t.seatKey); r("belts", t.beltItem); r("lineDesks", t.qSvc);
    r.list("lines", t.q, [](Rec& q, PaxWorld::QRt& l) {
        q("people", l.line); q("flights", l.flights); q("deadSince", l.deadSince); q("hour", l.hour); q("served", l.served); q("waitSum", l.waitSum); q("waitMax", l.waitMax);
    });
}

void Sim::paxIo(h5::File& f, bool write) {
    if (!pw) return;
    if (write) {
        // (the places of people who have left are not written: the lines count from the new list)
        std::vector<int> at(pw->pax.size(), -1);
        std::vector<Pax> here;
        for (size_t i = 0; i < pw->pax.size(); i++) if (pw->pax[i].alive) { at[i] = (int)here.size(); here.push_back(pw->pax[i]); }
        std::vector<PaxWorld::TermRt> terms = pw->terms;
        for (auto& t : terms) for (auto& q : t.q) for (int& i : q.line) i = at[i];
        writeList(f, "sim/passengers", here, [](Rec& r, Pax& a) { io(r, a); });
        writeList(f, "sim/terminals", terms, [](Rec& r, PaxWorld::TermRt& t) { io(r, t); });
        return;
    }
    std::vector<PaxWorld::TermRt> terms;
    std::vector<Pax> pax;
    if (!readList(f, "sim/terminals", terms, [](Rec& r, PaxWorld::TermRt& t) { io(r, t); }) || !readList(f, "sim/passengers", pax, [](Rec& r, Pax& a) { io(r, a); })) return;
    // nothing may point outside the lists, whatever the file says
    for (auto& t : terms) {
        t.qSvc.resize(t.q.size());
        for (auto& q : t.qSvc) q.erase(std::remove_if(q.begin(), q.end(), [&](int s) { return s < 0 || s >= (int)t.svcKey.size(); }), q.end());
        for (auto& q : t.q) q.line.erase(std::remove_if(q.line.begin(), q.line.end(), [&](int i) { return i < 0 || i >= (int)pax.size(); }), q.line.end());
    }
    for (auto& a : pax) {
        if (a.term < 0 || a.term >= (int)terms.size()) { a.alive = false; a.term = 0; continue; }
        const auto& t = terms[a.term];
        if (a.svc >= (int)t.svcKey.size()) a.svc = -1;
        if (a.lastSvc >= (int)t.svcKey.size()) a.lastSvc = -1;
        if (a.seat >= (int)t.seatKey.size()) a.seat = -1;
    }
    pw->terms = terms;
    pw->pax = pax;
    paxRehome();
    for (size_t t = 0; t < terms.size() && t < pw->terms.size(); t++) {   // how long people waited there this hour
        if (terms[t].id != pw->terms[t].id || terms[t].q.size() != pw->terms[t].q.size()) continue;
        for (size_t i = 0; i < terms[t].q.size(); i++) {
            const PaxWorld::QRt& o = terms[t].q[i];
            PaxWorld::QRt& n = pw->terms[t].q[i];
            n.hour = o.hour;
            n.deadSince = o.deadSince;
            for (int k = 0; k < 2; k++) { n.served[k] = o.served[k]; n.waitSum[k] = o.waitSum[k]; n.waitMax[k] = o.waitMax[k]; }
        }
    }
    PaxOps{*this, *pw}.staffUp();   // (the desks are open before the clock runs on)
}

void Sim::paxRehome() {
    if (!pw) { paxReset(); return; }
    PaxOps{*this, *pw}.rehome();
}

void Sim::paxFlyAway(int id) {
    if (!pw) return;
    PaxOps o{*this, *pw};
    for (size_t i = 0; i < pw->pax.size(); i++)
        if (pw->pax[i].alive && pw->pax[i].dep && pw->pax[i].flight == id) o.remove((int)i, true);
    for (auto& f : flights) if (f.id == id) o.releaseDesks(f);
}

void Sim::paxSync() {
    if (!pw) return;
    PaxOps{*this, *pw}.sync();
}

void Sim::paxUpdate(float dt) {
    if (!pw || dt <= 0) return;
    PaxOps{*this, *pw}.update(dt);
}

// Which gate the flight's passengers use. It goes by the stand (standGate); but a stand can change - the
// flight gets another one, or it is rebuilt from stairs to a bridge - while its passengers are on the way,
// and the new gate may be one nobody can get to. Then they are not sent there to stand before a wall: they
// board through the gate they know, or through any ground gate with a way to it.
void Sim::paxGate(Flight& f) const {
    const int hadT = f.gateTerm, had = f.gateItem;
    standGate(f);
    if (!pw || f.airline < 0) return;
    auto usable = [&](int t, int g) { return t >= 0 && t < (int)pw->terms.size() && g >= 0 && PaxOps::gateUsable(pw->terms[t], g); };
    if (usable(f.gateTerm, f.gateItem)) return;
    if (f.gateItem < 0 && !f.paxInit) return;   // none is needed (yet)
    int t = -1, g = -1;
    if (usable(hadT, had)) { t = hadT; g = had; }
    else {
        const bool intl = f.offer >= 0 && offers[f.offer].intl;
        int si = standIndex(f.stand), fewest = 1 << 30;
        float near = 0;
        for (size_t ti = 0; ti < pw->terms.size(); ti++)
            for (auto& ng : pw->terms[ti].nav->gates) {
                if (!ng.bus || (ng.zone == PaxZone::Intl) != intl || !usable((int)ti, ng.item)) continue;
                int use = 0;
                for (auto& o : flights) if (o.id != f.id && o.gateItem == ng.item && o.ph <= Phase::PushWait && !o.doorsClosed) use++;
                float d = si >= 0 ? dist(ng.pos, ap->stands[si].pos) : 0.0f;
                if (use < fewest || (use == fewest && d < near)) { fewest = use; near = d; t = (int)ti; g = ng.item; }
            }
        if (g < 0 && f.gateItem < 0 && hadT >= 0 && hadT < (int)pw->terms.size() && pw->terms[hadT].nav->gate(had)) { t = hadT; g = had; }   // (they stay where they are)
    }
    if (g < 0) return;
    if (f.gateItem >= 0 && had != g)
        if (const NavGate* bad = pw->terms[f.gateTerm].nav->gate(f.gateItem))
            f.note = "PASSENGERS CANNOT GET TO GATE " + bad->name + ": THEY BOARD THROUGH " + pw->terms[t].nav->gate(g)->name;
    f.gateTerm = t;
    f.gateItem = f.arrGate = g;
    f.landTerm = PaxOps::landOf(*pw, t);
}

// The gate of the stand it has, whatever the way to it is like.
void Sim::standGate(Flight& f) const {
    int had = f.gateItem;
    f.gateTerm = f.gateItem = f.arrGate = f.landTerm = -1;
    if (f.airline < 0 || !pw) return;
    int si = standIndex(f.stand);
    if (si < 0) return;
    if (ap->stands[si].boarding != Boarding::Jetway) {
        // No bridge: any ground gate of its kind (domestic or international) will do. Like a check-in
        // desk it is given to the flight when it is needed - from the landing until everybody is off,
        // and again from check-in on - and kept. No gate gets a second flight before every one has had one.
        bool off = f.ph >= Phase::Parked && f.deb >= f.paxIn && (f.debTotal == 0 || f.debSpawned >= f.debTotal || now > f.tPark + 5400);
        bool departing = f.paxInit || now >= f.sdt - std::max(opt[OT_CIOPEN] * 60.0 + 60, 5100.0) - 60;
        bool arriving = f.ph >= Phase::Approach && !off;
        if (!departing && !arriving) return;
        const Stand& s = ap->stands[si];
        int g = -1;
        std::vector<Airport::GroundGate> pool = ap->groundGates(s, f.offer >= 0 && offers[f.offer].intl ? 1 : 0);
        for (auto& c : pool) if (c.gate->id == had) g = had;
        if (g < 0) g = groundGate(f, s, false);
        else if (!f.gateMoved && f.ph == Phase::Parked && (!f.brdOpen || f.paxGate == 0) && f.tBoardPlan > 0 && now >= f.tBoardPlan - 900) {
            // shortly before boarding the gate is still full of another flight: to one that is free
            for (auto& o : flights)
                if (o.id != f.id && o.gateItem == g && o.brdOpen && !o.doorsClosed && o.ph == Phase::Parked && o.paxGate < o.paxDep - o.paxMissed - 10) {
                    int n = groundGate(f, s, true);
                    if (n < 0) break;   // (none is free: it looks again as long as nobody of this flight has gone through)
                    f.gateMoved = true;
                    std::string was, is;
                    for (auto& c : pool) { if (c.gate->id == g) was = c.gate->name; if (c.gate->id == n) is = c.gate->name; }
                    f.note = "GATE CHANGED: " + was + " > " + is + " (" + o.call + " IS STILL BOARDING AT " + was + ")";
                    g = n;
                    break;
                }
        }
        for (auto& c : pool) {
            if (c.gate->id != g) continue;
            int ti = (int)(c.term - ap->terminals.data());
            if (ti >= (int)pw->terms.size() || !pw->terms[ti].nav->gate(g)) return;
            f.gateTerm = ti;
            f.gateItem = f.arrGate = g;
            f.landTerm = PaxOps::landOf(*pw, ti);
        }
        return;
    }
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

// The ground gate for a flight at a stand without a bridge. Nobody assigns them. First comes the one
// the fewest flights use now - no gate gets a second flight before every one has one, like a check-in
// desk. Among equals the one that suits the aircraft: a big one goes where enough agents work, a small
// one leaves those gates free. Then the way: people walk to a stand at the terminal, a bus drives.
// How many gate agents a flight would like: a pair up to 150 passengers, two desks for a wide-body, three for a giant.
int Sim::gateAgentsWanted(int pax) { return pax <= 150 ? 2 : pax <= 330 ? 4 : 6; }

int Sim::groundGate(const Flight& f, const Stand& s, bool onlyFree) const {
    std::vector<Airport::GroundGate> pool = ap->groundGates(s, f.offer >= 0 && offers[f.offer].intl ? 1 : 0);
    int best = -1;
    double bs = 1e18;
    const int want = gateAgentsWanted(f.paxOut > 0 ? f.paxOut : f.ac ? f.ac->seats : 100);
    const bool bus = s.boarding == Boarding::Bus;
    for (auto& c : pool) {
        int ti = (int)(c.term - ap->terminals.data());
        if (ti >= (int)pw->terms.size()) continue;
        TermNav& nav = *pw->terms[ti].nav;
        const NavGate* g = nav.gate(c.gate->id);
        if (!g) continue;
        int use = 0;
        for (auto& o : flights)
            if (o.id != f.id && o.gateItem == c.gate->id && o.ph <= Phase::PushWait && !o.doorsClosed) use++;
        if (onlyFree && use) continue;
        // a gate nobody can get to (no way in from any door or connector) only when there is no other
        int rg = nav.regionAt(g->floor, g->lounge);
        bool way = false;
        for (auto& d : nav.doors) if (!way && nav.reach(nav.regionAt(d.floor, d.inside), rg)) way = true;
        for (auto& k : nav.conns) if (!way && nav.reach(nav.regionAt(k.floor, k.at), rg)) way = true;
        int agents = 0;
        for (auto& v : nav.services) if (v.kind == SV_GATEDESK && v.gate == c.gate->id) agents++;
        double suits = agents < want ? (want - agents) * 400.0 : (agents - want) * 150.0;
        double sc = (way ? 0.0 : 1e9) + use * 1e6 + suits + c.d * (bus ? 0.1 : 1.0);
        if (sc < bs) { bs = sc; best = c.gate->id; }
    }
    return best;
}

// Until when a flight waits for passengers who have checked in but are not at the gate: ten minutes
// at most (the COO may make it less) after its departure time.
// (Boarding that opened late - no stairs, no bus, the cabin not clean - is not the passengers' fault: they
// get three minutes from then on at least.)
double Sim::paxWaitUntil(const Flight& f) const {
    double t = f.sdt + std::min(opt[OT_LATEWAIT], 10) * 60.0;
    return f.brdOpen ? std::max(t, f.tBoard + 180) : t;
}

float Sim::paxBoardSecs(const Flight& f) const {
    if (f.gateItem < 0 || !pw || f.gateTerm < 0) return 1.0f / 0.30f;
    const TermNav& nav = *pw->terms[f.gateTerm].nav;
    int n = 0;
    for (auto& s : nav.services) if (s.kind == SV_GATEDESK && s.gate == f.gateItem) n++;
    float agents = (svcTime(SV_GATEDESK) + 0.1f * svcExtra(SV_GATEDESK) + 2.6f) / (float)std::max(1, n);
    int si = standIndex(f.stand);
    if (si < 0 || ap->stands[si].boarding == Boarding::Bus) return agents;
    // ... and through the doors of the aircraft, one after the other: two doors take them twice as fast
    return std::max(agents, (ap->stands[si].boarding == Boarding::Jetway ? 2.2f : 2.9f) / (float)doorsFor(f, ap->stands[si]));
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
        bool outside = a.doorWalk && !pointInPoly(a.pos, floorPts(*T.poly, a.floor));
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
        // (no suitcase: it is checked in, still on the belt, or there never was one)
        sp.carry = a.carry | (a.dep ? a.bagIn || a.online : !a.bags || a.bagWait < 0 ? true : false) * 4;
        if (a.st == S_VISIT) sp.gesture = 2;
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
        if (a.doorWalk) { c.outside++; continue; }
        c.inside++;
        if (a.st == S_VISIT || a.goal == G_VISIT) { c.visiting++; continue; }
        if (a.st == S_QUEUE || a.st == S_SERVE) c.queuing++;
        else if (a.st == S_SEATED) c.seated++;
        else if (a.st == S_STANDING || a.st == S_BELT || a.st == S_STUCK) c.standing++;
        else c.walking++;
    }
    return c;
}

PaxAudit Sim::paxAudit() const {
    PaxAudit c;
    if (!pw) return c;
    std::map<int, int> left;   // per flight: booked passengers still to be accounted for
    for (auto& f : flights)
        if (f.paxInit && f.ph != Phase::Done && f.ph != Phase::Cancelled) left[f.id] = f.paxDep - f.paxGate - f.paxMissed;
    for (auto& a : pw->pax) {
        if (!a.alive) continue;
        if (a.dep && !a.missed) {
            auto it = left.find(a.flight);
            if (it != left.end()) it->second--;
        }
        if (a.st == S_PENDING || a.hidden || a.doorWalk) continue;
        if (!insideOrOn(a.pos, floorPts(*pw->terms[a.term].poly, a.floor), 0.3f)) c.outside++;
    }
    for (auto& e : left) c.lost += std::abs(e.second);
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
    // a line that is far too long for its desks: who stands at its end misses the flight
    for (auto& T : pw->terms) {
        const TermNav& nav = *T.nav;
        for (int k = 0; k < SV_KINDS; k++) {
            if (k == SV_GATEDESK) continue;
            int people = 0, open = 0, all = 0;
            for (size_t qi = 0; qi < nav.queues.size(); qi++) {
                if (nav.queues[qi].kind != k) continue;
                people += (int)T.q[qi].line.size();
                open += PaxOps::openAt(T, (int)qi);
                all += (int)nav.queues[qi].services.size();
            }
            float each = svcTime(k) + 3.5f + (k == SV_SECURITY ? 0.0f : 0.1f * svcExtra(k));
            float wait = (float)people * each / (float)std::max(1, open) / 60.0f;
            if (people < 40 || wait < 20) continue;
            int want = open + (int)std::ceil((float)people * each / 3600.0f);   // so many more keep up with who comes in an hour
            char b[260];
            const char* what = k == SV_SECURITY ? "SECURITY LANES" : k == SV_PASSPORT ? "PASSPORT BOOTHS OR E-GATES" : k == SV_CHECKIN ? "CHECK-IN DESKS OR SELF CHECK-IN MACHINES"
                               : k == SV_KIOSK ? "SELF CHECK-IN MACHINES" : svcName(k);
            snprintf(b, sizeof b, "%s: %d PEOPLE IN LINE AT %s, ABOUT %.0f MIN. DO THIS: ", T.poly->name.c_str(), people, svcName(k), wait);
            std::string s = b;
            if (open < all) snprintf(b, sizeof b, "%d OF %d ARE CLOSED - HIRE STAFF FOR THEM (HR)%s", all - open, all, want > all ? ", AND BUILD MORE" : "");
            else snprintf(b, sizeof b, "BUILD %d MORE %s (THERE ARE %d)", std::max(1, want - all), what, all);
            return s + b;
        }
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
            case G_VISIT: return std::string("THERE IS TIME: WALKING TO THE ") + (a.place >= 0 && a.place < (int)T.places.size() ? placeDef(T.places[a.place].kind).name : "SHOP");
            default: return a.missed ? "MISSED THE FLIGHT - WALKING OUT" : "WALKING OUT OF THE TERMINAL";
        }
    };
    std::string now_;
    const LandPlace* lp = nullptr;
    if (a.land >= 0) for (auto& p : landPlan(*ap).places) if (p.id == a.land) lp = &p;
    if (a.doorWalk) {
        const bool away = a.after == AF_REMOVE || a.after == AF_AWAY;
        if (!lp) now_ = away ? "LEAVING: PICKED UP BY CAR AT THE DOOR" : "SET DOWN BY CAR AT THE DOOR";
        else if (a.st == S_WAIT) now_ = std::string(landCars(lp->kind) ? "AT THE CAR IN THE " : "WAITING AT THE ") + freeKind(lp->kind).name;
        else now_ = std::string(away ? "WALKING TO THE " : "COMING FROM THE ") + freeKind(lp->kind).name;
    } else switch (a.st) {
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
        case S_BELT: now_ = f && f->bagsOut && now >= f->tBags ? "AT THE BELT: THE BAGS ARE COMING OUT" : "AT THE BELT: THE BAGGAGE TRAIN IS NOT HERE YET"; break;
        case S_VISIT: now_ = std::string(a.seated ? "SITTING IN THE " : "AT THE ") + (a.place >= 0 && a.place < (int)T.places.size() ? placeDef(T.places[a.place].kind).name : "SHOP"); break;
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
            else snprintf(b, sizeof b, "DEPARTURE TIME WAS %.0f MIN AGO - THE FLIGHT WAITS %d MIN FOR PASSENGERS WHO HAVE CHECKED IN", -left / 60.0, opt[OT_LATEWAIT]);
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

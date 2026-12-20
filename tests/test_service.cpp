// test_service.cpp - big aircraft are served through several doors: two to four stair trucks and as
// many apron buses on a stand without a bridge, two tunnels at a double bridge. And the ground gates
// go to the flights by size: the big aircraft to the gates with the most agents.
#include "aircraft3d.h"
#include "kit.h"
#include "test.h"
#include <algorithm>
#include <cmath>
#include <map>

using namespace kit;

namespace {

// Stands for wide-bodies: n remote ones (or, with a bridge each, at the terminal), ground gates with the
// given number of desks, a vehicle park and a depot on the apron.
struct Big {
    Airport ap;
    std::vector<int> stands, gates;
    int term = -1;
};
Big bigApron(int n, const std::vector<int>& desks, bool bridges = false) {
    Big r;
    Airport& ap = r.ap;
    const float W = 85.0f * n;
    runway(ap, {-900, -560}, {3000, -560}, 60);
    r.term = area(ap, EntType::Terminal, box(0, 0, 400, 60));
    floors(ap, r.term, bridges ? 2 : 1);
    item(ap, r.term, 0, ItemType::Entrance, {200, 60});
    item(ap, r.term, 0, ItemType::Entrance, {160, 60});
    wall(ap, r.term, 0, {{0, 34}, {400, 34}});
    zone(ap, r.term, 0, TZoneType::Secured, box(0, 0, 400, 34));
    for (int i = 0; i < 12; i++) item(ap, r.term, 0, ItemType::Security, {150.0f + 8 * i, 34});
    item(ap, r.term, 0, ItemType::ExitDoor, {270, 34}, -90);
    item(ap, r.term, 0, ItemType::ExitDoor, {280, 34}, -90);
    for (int i = 0; i < 24; i++) item(ap, r.term, 0, ItemType::CheckIn, {20.0f + 6.0f * i, 52}, 90);
    item(ap, r.term, 0, ItemType::Baggage, {300, 16});
    item(ap, r.term, 0, ItemType::Baggage, {340, 16});
    area(ap, EntType::Apron, box(-10, -420, std::max(W, 400.0f) + 60, 0));
    const float y = bridges ? -50.0f : -260.0f, lane = bridges ? -150.0f : -360.0f;
    for (int i = 0; i < n; i++) r.stands.push_back(stand(ap, {45.0f + i * 85.0f, y}, 90, 'E'));
    path(ap, {{-60, lane}, {W + 20, lane}}, 23);
    path(ap, {{-60, lane}, {-60, -560}}, 23);
    for (int id : r.stands) { const Stand* s = ap.findStand(id); path(ap, {{s->pos.x, lane}, s->entrance()}, 23); }
    if (bridges) {
        zone(ap, r.term, 1, TZoneType::Secured, box(0, 0, 400, 60));
        item(ap, r.term, 0, ItemType::Escalator, {240, 12});
        for (int i = 0; i < n; i++) {
            int g = item(ap, r.term, 1, ItemType::Gate, {28.0f + i * 85.0f, 0}, -90);
            CHECK(link(ap, r.term, 1, g, r.stands[i]));
            gateKit(ap, term(ap, r.term), 1, g);
            r.gates.push_back(g);
        }
    }
    for (size_t i = 0; i < desks.size(); i++) {
        int g = item(ap, r.term, 0, ItemType::BusGate, {30.0f + i * 60.0f, 0}, -90);
        gateKit(ap, term(ap, r.term), 0, g, nullptr, desks[i]);
        r.gates.push_back(g);
    }
    area(ap, EntType::VehiclePark, box(std::max(W, 400.0f) + 60, -300, std::max(W, 400.0f) + 160, -200), VP_GSE);
    area(ap, EntType::VehiclePark, box(std::max(W, 400.0f) + 60, -190, std::max(W, 400.0f) + 130, -150), VP_DEPOT);
    ap.resolve();
    return r;
}

struct Took { double off = 0, on = 0; int flights = 0, late = 0, trucks = 0, buses = 0, sides = 0; std::string text; };
// Only wide-bodies, a day of them: how long the passengers took to get off and on, and what was there.
Took day(Big& r, int stairs, int buses, double hours = 14) {
    Took t;
    Sim sim;
    sim.newGame(60e6, true);
    sim.gaShare = false;
    sim.attach(&r.ap, "");
    sim.setService(1, stairs, buses);
    for (size_t i = 0; i < sim.offers.size(); i++) if (sim.offers[i].active) sim.setOffer((int)i, false);
    for (int k = 0; k < V_KINDS; k++) while (sim.fleetParked(k) < std::max(12, sim.fleetNeed(k))) if (sim.buyVehicle(k).rfind("BOUGHT", 0) != 0) break;
    sim.hire(SR_DRIVER, 80);
    sim.hire(SR_RAMP, 40);
    sim.hire(SR_CLEANER, 40);
    int perDay = 0;
    for (size_t i = 0; i < sim.offers.size() && perDay < 4 * (int)r.stands.size(); i++) {
        const Offer& o = sim.offers[i];
        const AircraftInfo* ac = aircraftById(o.type);
        int c = 0;
        if (!ac || ac->kind != 'w' || aircraftDoors(ac).size() < 3 || ac->seats < 250) continue;
        sim.offers[i].intl = false;      // (the test terminal has no border)
        if (o.night || o.hubOnly || !sim.offerProblem((int)i, &c).empty() || c) continue;
        sim.setOffer((int)i, true);
        perDay += o.perDay;
    }
    sim.setOpen(true);
    sim.speedIdx = 3;
    struct Mark { double park = 0, off = 0, brd = 0, on = 0; int in = 0, out = 0; };
    std::map<int, Mark> m;
    for (double end = sim.now + hours * 3600; sim.now < end;) {
        sim.update(0.1f);
        for (auto& f : sim.flights) {
            if (f.ph != Phase::Parked || f.airline < 0) continue;
            Mark& k = m[f.id];
            if (!k.park) { k.park = sim.now; k.in = f.paxIn; k.out = f.paxOut; }
            if (f.deb >= f.paxIn && !k.off) k.off = sim.now;
            if (f.brdOpen && !k.brd) k.brd = sim.now;
            if (f.doorsClosed && !k.on) k.on = sim.now;
            int trucks = 0, at = 0;
            for (auto& v : sim.vehicles) if (v.flight == f.id) { trucks += v.kind == V_STAIRS && v.state == 2; at += v.kind == V_BUS; }
            t.trucks = std::max(t.trucks, trucks);
            t.buses = std::max(t.buses, at);
            int up = 1;
            for (auto& d : f.more) up += d.up;
            t.sides = std::max(t.sides, up);
            CHECK(f.deb <= f.paxIn && f.brd <= std::max(f.paxOut, f.paxDep));
        }
    }
    for (auto& e : m) if (e.second.off && e.second.on && e.second.in > 100) {
        t.flights++;
        t.off += (e.second.off - e.second.park) / e.second.in;
        t.on += (e.second.on - e.second.brd) / e.second.out;
    }
    if (t.flights) { t.off /= t.flights; t.on /= t.flights; }
    t.late = sim.sumDays(0).late;
    t.text = TextFormat("%d flights, %.2f s off and %.2f s on per passenger, %d late; %d stair trucks, %d buses, %d doors at most; off-road %d, missed %d", t.flights, t.off, t.on, t.late, t.trucks, t.buses, t.sides, sim.offroad, sim.missedPax);
    CHECK_EQ(sim.paxAudit().lost, 0);
    CHECK_EQ(sim.offroad, 0);
    return t;
}

}  // namespace

TEST(service_doors_of_the_types) {
    auto n = [](const char* id) { const AircraftInfo* a = aircraftById(id); CHECK(a != nullptr); return a ? (int)aircraftDoors(a).size() : 0; };
    CHECK_EQ(n("A320"), 2);
    CHECK_EQ(n("B737"), 2);
    CHECK(n("A333") >= 3);
    CHECK_EQ(n("B77W"), 4);
    CHECK_EQ(n("A388"), 4);
    for (int i = 0; i < aircraftTypeCount(); i++) {
        const AircraftInfo* a = aircraftType(i);
        float fwd, side, sill;
        aircraftDoor(a, fwd, side, sill);
        const std::vector<AcDoor>& d = aircraftDoors(a);
        CHECK(!d.empty() && fabsf(d[0].fwd - fwd) < 0.01f);
        for (auto& x : d) CHECK(fabsf(x.fwd) < a->L * 0.5f && x.sill > 0.2f && x.sill < 7.5f && x.side > 0.4f && x.side < a->W);
        if (d.size() > 1) CHECK(d[1].fwd < d[0].fwd - 5);
    }
}

TEST(service_more_stairs_and_buses_are_faster) {
    Big r = bigApron(3, {3, 3});
    Took one = day(r, 1, 2), three = day(r, 3, 6);
    printf("\n        1 stairs, 2 buses: %s\n        3 stairs, 6 buses: %s", one.text.c_str(), three.text.c_str());
    CHECK(one.flights >= 5 && three.flights >= 5);
    CHECK_EQ(one.trucks, 1);
    CHECK_EQ(three.trucks, 3);
    CHECK(one.buses <= 2);
    CHECK(three.buses > 3 && three.buses <= 6);
    CHECK(three.off < one.off * 0.6);
    CHECK(three.on < one.on);
    CHECK(three.late <= one.late);
}

TEST(service_double_bridge_is_faster) {
    Big r = bigApron(4, {}, true);
    for (auto& s : r.ap.stands) CHECK(canDoubleBridge(s));
    Took one = day(r, 1, 2);
    for (auto& s : r.ap.stands) s.bridges = 2;
    r.ap.resolve();
    Took two = day(r, 1, 2);
    printf("\n        single: %s\n        double: %s", one.text.c_str(), two.text.c_str());
    CHECK(one.flights >= 5 && two.flights >= 5);
    CHECK_EQ(one.sides, 1);
    CHECK_EQ(two.sides, 2);
    CHECK_EQ(two.trucks, 0);
    CHECK(two.off < one.off * 0.65);
}

// One small gate (a desk) and one big one (three desks): the wide-bodies board at the big one, the small
// aircraft at the small one, as long as both are free.
TEST(service_big_aircraft_get_the_gates_with_the_most_agents) {
    Big r = bigApron(5, {1, 3, 1, 2});
    std::map<int, int> agents;
    for (auto& v : nav(r.ap, r.term).services) if (v.kind == SV_GATEDESK) agents[v.gate]++;
    CHECK_EQ(agents[r.gates[0]], 2);
    CHECK_EQ(agents[r.gates[1]], 6);
    Sim sim;
    sim.newGame(60e6, true);
    sim.gaShare = false;
    sim.attach(&r.ap, "");
    int wide = 0, small = 0;
    for (size_t i = 0; i < sim.offers.size(); i++) {
        Offer& o = sim.offers[i];
        const AircraftInfo* ac = aircraftById(o.type);
        if (!ac || o.night || o.hubOnly || ac->kind == 'p' || ac->kind == 's') continue;
        int& n = ac->kind == 'w' ? wide : small;
        int c = 0;
        o.intl = false;
        if (n >= (ac->kind == 'w' ? 6 : 14) || (ac->kind == 'w' && ac->seats < 280) || (ac->kind != 'w' && ac->seats > 150)) continue;
        if (!sim.offerProblem((int)i, &c).empty() || c) continue;
        sim.setOffer((int)i, true);
        n += o.perDay;
    }
    CHECK(wide >= 4 && small >= 8);
    sim.setOpen(true);
    sim.speedIdx = 3;
    double sum[2] = {0, 0};
    int cnt[2] = {0, 0};
    std::map<int, int> had;
    for (double end = sim.now + 13 * 3600; sim.now < end;) {
        sim.update(0.1f);
        for (auto& f : sim.flights) {
            if (f.airline < 0 || f.ph > Phase::PushWait) continue;
            if (f.gateItem >= 0 && had[f.id] != f.gateItem) { int k = f.ac->kind == 'w' ? 1 : 0; sum[k] += agents[f.gateItem]; cnt[k]++; }
            had[f.id] = f.gateItem;
        }
    }
    printf("   gate agents: small aircraft %.1f, wide-bodies %.1f (%d and %d gates given out)", sum[0] / std::max(1, cnt[0]), sum[1] / std::max(1, cnt[1]), cnt[0], cnt[1]);
    CHECK(cnt[0] >= 5 && cnt[1] >= 3);
    CHECK(sum[1] / std::max(1, cnt[1]) > sum[0] / std::max(1, cnt[0]) + 1.5);
}

// One stair truck and one bus for six stands and only two small gates: the aircraft are served late, boarding
// often opens long after the departure time, and two flights share a gate. Whoever sits at the gate then still goes aboard.
TEST(service_late_boarding_leaves_nobody_at_the_gate) {
    Big r = bigApron(6, {1, 1});
    Sim sim;
    sim.newGame(60e6, true);
    sim.gaShare = false;
    sim.autoFleet = false;
    sim.attach(&r.ap, "");
    for (int k : {V_STAIRS, V_BUS}) while (sim.fleetParked(k) > 1) if (sim.sellVehicle(k).rfind("SOLD", 0) != 0) break;
    sim.autoFleet = false;
    int perDay = 0;
    for (size_t i = 0; i < sim.offers.size() && perDay < 40; i++) {
        Offer& o = sim.offers[i];
        const AircraftInfo* ac = aircraftById(o.type);
        int c = 0;
        if (!ac || ac->kind != 'n' || ac->seats < 150 || o.night || o.hubOnly) continue;
        o.intl = false;
        if (!sim.offerProblem((int)i, &c).empty() || c) continue;
        sim.setOffer((int)i, true);
        perDay += o.perDay;
    }
    sim.setOpen(true);
    sim.speedIdx = 3;
    int lateOpen = 0, left = 0, worst = 0;
    std::map<int, bool> seen;
    for (double end = sim.now + 16 * 3600; sim.now < end;) {
        sim.update(0.1f);
        for (auto& f : sim.flights) {
            if (f.airline < 0 || !f.doorsClosed || seen[f.id]) continue;
            seen[f.id] = true;
            if (f.tBoard > f.sdt + 600) { lateOpen++; left += f.paxMissed; worst = std::max(worst, f.paxMissed * 100 / std::max(1, f.paxDep)); }
        }
    }
    printf("   %d flights a day, %d of %d boarded more than ten minutes after their time; they left %d behind (at worst %d %%)", perDay, lateOpen, (int)seen.size(), left, worst);
    CHECK(lateOpen >= 3);
    CHECK(worst <= 20);
}

// The player builds bridges while flights on those stands are in the middle of boarding by bus (and takes
// them away again): nobody waits for a bus that does not come any more, every aircraft leaves.
TEST(service_a_stand_is_rebuilt_in_the_middle_of_it) {
    Big r = bigApron(4, {}, true);
    item(r.ap, r.term, 0, ItemType::BusGate, {30, 0}, -90);
    item(r.ap, r.term, 0, ItemType::BusGate, {330, 0}, -90);
    Airport bridges = r.ap, buses = r.ap;
    for (auto& s : buses.stands) { s.boarding = Boarding::Bus; s.gateId = s.gate2Id = -1; }
    buses.resolve();
    for (auto& s : buses.stands) CHECK(s.boarding == Boarding::Bus);
    r.ap = buses;
    Sim sim;
    sim.newGame(60e6, true);
    sim.gaShare = false;
    sim.attach(&r.ap, "");
    int perDay = 0;
    for (size_t i = 0; i < sim.offers.size() && perDay < 22; i++) {
        Offer& o = sim.offers[i];
        const AircraftInfo* ac = aircraftById(o.type);
        int c = 0;
        if (!ac || ac->kind == 'p' || ac->seats < 120 || o.night || o.hubOnly) continue;
        o.intl = false;
        if (!sim.offerProblem((int)i, &c).empty() || c) continue;
        sim.setOffer((int)i, true);
        perDay += o.perDay;
    }
    sim.setOpen(true);
    sim.speedIdx = 3;
    int swaps = 0, worst = 0;
    bool jet = false;
    double next = 0;
    for (double end = sim.now + 15 * 3600; sim.now < end;) {
        sim.update(0.1f);
        int busy = 0;
        for (auto& f : sim.flights) {
            if (f.ph != Phase::Parked || f.airline < 0) continue;
            worst = std::max(worst, (int)((sim.now - std::max(f.sdt, f.tPark)) / 60));
            if ((f.brdOpen && !f.doorsClosed && f.brd > 5 && f.brd < f.paxOut - 40) || (f.deb > 20 && f.deb < f.paxIn - 30)) busy++;
        }
        if (busy && sim.now > next) {   // now: the other kind of stand
            jet = !jet;
            swaps++;
            next = sim.now + 2400;
            r.ap = jet ? bridges : buses;
            sim.attach(&r.ap, "");
        }
    }
    printf("   %d times rebuilt, %d flights handled, none stood more than %d minutes past its time; %d left behind", swaps, sim.handled, worst, sim.missedPax);
    CHECK(swaps >= 6);
    CHECK(sim.handled >= perDay / 2);
    CHECK(worst < 90);
    CHECK_EQ(sim.paxAudit().lost, 0);
}

// Passengers sit at a ground gate when the player gives their stand a bridge (and the other way round):
// they walk over to the new gate. When nobody can get to that gate (way = false: no stairs lead up to it)
// they are not sent there to stand before a wall: they board through a gate they can reach.
static void gateChange(bool toJet, bool way) {
    Big r = bigApron(4, {}, true);
    item(r.ap, r.term, 0, ItemType::BusGate, {30, 0}, -90);
    item(r.ap, r.term, 0, ItemType::BusGate, {330, 0}, -90);
    for (auto& g : r.ap.terminals[0].floors[0].items) if (g.type == ItemType::BusGate) { int id = g.id; gateKit(r.ap, term(r.ap, r.term), 0, id, nullptr, 2); break; }
    for (size_t i = r.ap.terminals[0].floors[0].items.size(); i-- > 0;) {
        TermItem& it = r.ap.terminals[0].floors[0].items[i];
        if (it.type == ItemType::BusGate && fabsf(it.pos.x - 330) < 2) { int id = it.id; gateKit(r.ap, term(r.ap, r.term), 0, id, nullptr, 2); break; }
    }
    if (!way) {
        auto& v = r.ap.terminals[0].floors[0].items;
        v.erase(std::remove_if(v.begin(), v.end(), [](const TermItem& t) { return t.type == ItemType::Escalator; }), v.end());
    }
    Airport bridges = r.ap, buses = r.ap;
    for (auto& s : buses.stands) { s.boarding = Boarding::Bus; s.gateId = s.gate2Id = -1; }
    buses.resolve();
    r.ap = toJet ? buses : bridges;
    Sim sim;
    sim.newGame(60e6, true);
    sim.gaShare = false;
    sim.attach(&r.ap, "");
    int perDay = 0;
    for (size_t i = 0; i < sim.offers.size() && perDay < 16; i++) {
        Offer& o = sim.offers[i];
        const AircraftInfo* ac = aircraftById(o.type);
        int c = 0;
        if (!ac || ac->kind == 'p' || ac->seats < 120 || o.night || o.hubOnly) continue;
        o.intl = false;
        if (!sim.offerProblem((int)i, &c).empty() || c) continue;
        sim.setOffer((int)i, true);
        perDay += o.perDay;
    }
    sim.setOpen(true);
    sim.speedIdx = 3;
    int changed = 0, stuck = 0, booked = 0, missed = 0, sat = 0;
    std::map<int, int> was;
    std::map<int, bool> moved, seen;
    bool done = false;
    for (double end = sim.now + 8 * 3600; sim.now < end;) {
        sim.update(0.1f);
        if (!done) {
            int wait = 0;
            for (auto& f : sim.flights) if (f.airline >= 0 && f.ph == Phase::Parked && f.paxInit && !f.brdOpen && f.sdt - sim.now < 2700) wait++;
            if (wait && sim.paxCount().seated > 40) {
                for (auto& f : sim.flights) if (f.paxInit && !f.doorsClosed) was[f.id] = f.gateItem;
                sat = sim.paxCount().seated;
                r.ap = toJet ? bridges : buses;
                sim.attach(&r.ap, "");
                done = true;
            }
            continue;
        }
        if (sim.paxWarning().find("CANNOT FIND") != std::string::npos) stuck++;
        for (auto& f : sim.flights) {
            if (!was.count(f.id) || f.ph > Phase::PushWait) continue;
            if (f.gateItem != was[f.id] && !moved[f.id]) { moved[f.id] = true; changed++; }
            if (f.doorsClosed && !seen[f.id]) { seen[f.id] = true; booked += f.paxDep; missed += f.paxMissed; }
        }
    }
    printf("\n        %s, %s: %d sat at the gates, %d of %d flights got another gate, %d of %d passengers left behind, %d steps with somebody stuck", toJet ? "stairs to bridge" : "bridge to stairs",
           way ? "with a way" : "no way to the bridge gate", sat, changed, (int)was.size(), missed, booked, stuck);
    CHECK(done && !was.empty() && booked > 50);
    if (way || !toJet) CHECK(changed > 0);
    else CHECK_EQ(changed, 0);
    CHECK(missed * 25 <= booked);
    CHECK_EQ(sim.trapped, 0);
    CHECK_EQ(stuck, 0);
    CHECK_EQ(sim.paxAudit().lost, 0);
}

TEST(service_passengers_follow_the_gate_change) {
    gateChange(true, true);
    gateChange(false, true);
    gateChange(true, false);
}

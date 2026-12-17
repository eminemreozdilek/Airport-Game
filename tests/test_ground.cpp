// test_ground.cpp - aircraft and vehicles on the ground keep out of each other's space: aircraft
// never overlap (also wide-bodies in heavy traffic), vehicles drive on aprons, in their parks and on
// service roads only, wait for one another and park in their own bays.
#include "kit.h"
#include "sim.h"
#include "test.h"
#include "tut2.h"

using namespace kit;

namespace {
struct Run { int aa = 0, av = 0, vv = 0, samples = 0, vehicles = 0, handled = 0, offroad = 0; std::string first; };
// hours of operations on a busy day: contracts that find their stands are signed until there are
// ten flights a day for every airline stand (heavy: the wide-bodies first, and contracts of which a
// few flights find no stand as well, up to twelve). Every 6 simulated seconds the aircraft and
// vehicles are checked for overlaps.
Run operate(Airport& ap, int hours, bool heavy = false) {
    Run r;
    Sim sim;
    sim.attach(&ap, "");
    sim.setOpen(true, true);   // the old way of starting: every stand occupied at once
    sim.speedIdx = 4;
    sim.update(0.1f);
    int stands = 0, perDay = 0;
    for (auto& s : ap.stands) if (s.use == 0) stands++;
    for (auto& o : sim.offers) if (o.active) perDay += o.perDay;
    for (int pass = heavy ? 0 : 1; pass < 2; pass++)
        for (size_t i = 0; i < sim.offers.size() && perDay < stands * (heavy ? 12 : 10); i++) {
            const AircraftInfo* a = aircraftById(sim.offers[i].type);
            int c = 0;
            if (sim.offers[i].active || (pass == 0 && (!a || a->kind != 'w'))) continue;
            if (!sim.offerProblem((int)i, &c).empty() || (!heavy && c > 0)) continue;
            sim.setOffer((int)i, true);
            perDay += sim.offers[i].perDay;
        }
    std::vector<GroundOverlap> ov;
    for (int i = 0; i < hours * 600; i++) {
        sim.update(0.1f);
        sim.overlaps(ov);
        r.samples++;
        for (auto& o : ov) {
            int k = (int)o.vehA + (int)o.vehB;
            (k == 0 ? r.aa : k == 1 ? r.av : r.vv)++;
            if (k == 0 && r.first.empty()) r.first = sim.clockText() + " " + o.text;
        }
    }
    r.vehicles = (int)sim.vehicles.size();
    r.handled = sim.handled;
    r.offroad = sim.offroad;
    return r;
}
std::string describe(const Run& r) {
    char b[200];
    snprintf(b, sizeof b, "aircraft-aircraft %d, aircraft-vehicle %d, vehicle-vehicle %d samples of %d x %d vehicles; handled %d, off-road trips %d",
             r.aa, r.av, r.vv, r.samples, r.vehicles, r.handled, r.offroad);
    return b + (r.first.empty() ? std::string() : "\n           first: " + r.first);
}
}  // namespace

TEST(ground_aircraft_never_overlap_widebodies) {
    // the demo airport with three of its stands made code E, every contract signed: B763, B789, A359,
    // A333, B77W taxi among the narrow-bodies, and wait for stands, at junctions and at the runway
    Airport ap = Airport::demo();
    for (auto& s : ap.stands)
        if (s.name == "A7" || s.name == "A8" || s.name == "A9") {
            Vec2 front = s.front();
            // code E width, and just long enough for a 777-300ER: the lane behind is too close for the
            // standard 90 m (a code E wing needs 40 m from it), so the nose stops near the front
            s.width = 75;
            s.length = 75;
            s.code = 'E';
            s.pos = front - s.nose() * (s.length * 0.5f);
        }
    for (auto& p : ap.paths) p.width = std::max(p.width, 23.0f);   // code E needs 23 m of taxiway all the way
    ap.normalizeJoins();
    Run r = operate(ap, 8, true);
    CHECK_MSG(r.aa == 0, describe(r));
    CHECK_MSG(r.handled > 40, describe(r));
}

TEST(ground_tutorial_airport_keeps_clear) {
    Tut2 k = tutorial2();
    Run r = operate(k.ap, 6);
    CHECK_MSG(r.aa == 0, describe(r));
    CHECK_MSG(r.vv < r.samples * r.vehicles / 200, describe(r));   // under half a percent of the vehicle time
    CHECK_MSG(r.offroad == 0, describe(r));
    CHECK_MSG(r.handled >= 18, describe(r));
}

TEST(ground_demo_airport_keeps_clear) {
    Airport ap = Airport::demo();
    Run r = operate(ap, 6);
    CHECK_MSG(r.aa == 0, describe(r));
    CHECK_MSG(r.vv < r.samples * r.vehicles / 200, describe(r));
    CHECK_MSG(r.offroad == 0, describe(r));
    // 38: since the ICAO landing roll the narrow-bodies can't make the 1500 m exit and roll on to
    // the far end, so each arrival holds the runway longer
    CHECK_MSG(r.handled >= 38, describe(r));
}

TEST(ground_without_vehicle_parks_keeps_clear) {
    // the saved airport has no vehicle park: each stand keeps its own equipment in its corners
    Airport ap;
    ap.load("tests/data/two_floors_unjoined.apt");
    addMissingFloorLinkEnds(ap, ap.terminals[0]);
    ap.resolve();
    Run r = operate(ap, 6);
    CHECK_MSG(r.aa == 0, describe(r));
    CHECK_MSG(r.vv < r.samples * r.vehicles / 200, describe(r));
    CHECK_MSG(r.handled >= 18, describe(r));
}

TEST(ground_local_equipment_waits_in_its_own_stand) {
    Airport ap;
    ap.load("tests/data/two_floors_unjoined.apt");
    Sim sim;
    sim.attach(&ap, "");
    sim.setOpen(true, true);   // the old way of starting: every stand occupied at once
    int inOwn = 0, local = 0;
    for (auto& v : sim.vehicles) {
        if (v.localStand < 0) continue;
        local++;
        const Stand& s = ap.stands[v.localStand];
        Vec2 d = v.home - s.pos;
        if (fabsf(dot(d, s.nose())) <= s.length * 0.5f && fabsf(dot(d, s.side())) <= s.width * 0.5f) inOwn++;
        // never on another stand
        for (size_t si = 0; si < ap.stands.size(); si++) {
            if ((int)si == v.localStand) continue;
            const Stand& o = ap.stands[si];
            Vec2 e = v.home - o.pos;
            CHECK(!(fabsf(dot(e, o.nose())) <= o.length * 0.5f && fabsf(dot(e, o.side())) <= o.width * 0.5f));
        }
    }
    CHECK(local > 50);
    CHECK_EQ(inOwn, local);
}

TEST(drive_grid_keeps_to_aprons_roads_and_parks) {
    Tut2 k = tutorial2();
    DriveGrid g;
    g.build(k.ap);
    CHECK(g.w > 0);
    auto at = [&](Vec2 p) { int c = g.cellAt(p); return c >= 0 && g.open(c, -1, -1); };
    CHECK(at({0, 200}));                     // contact apron
    CHECK(at({500, 180}));                   // remote apron
    CHECK(at({200, 260}));                   // bus park
    CHECK(at({250, 296}));                   // service road
    CHECK(!at({0, 50}));                     // grass
    CHECK(!at({0, 330}));                    // inside the terminal
    CHECK(!at({tut2::kJetX[0], tut2::kJetY})); // a stand (not the one you serve)
    // from the bus park to the remote apron, never through a stand
    std::vector<Vec2> p;
    CHECK(g.route({200, 260}, {500, 160}, -1, -1, {}, p));
    for (size_t i = 0; i + 1 < p.size(); i++)
        for (float u = 0; u <= 1; u += 0.05f) {
            Vec2 q = lerp(p[i], p[i + 1], u);
            for (auto& s : k.ap.stands) {
                Vec2 d = q - s.pos;
                CHECK(!(fabsf(dot(d, s.nose())) < s.length * 0.5f && fabsf(dot(d, s.side())) < s.width * 0.5f));
            }
        }
}

TEST(drive_vehicle_reach_is_checked) {
    Tut2 k = tutorial2();
    CHECK_MSG(vehicleReachProblem(k.ap).empty(), vehicleReachProblem(k.ap));
    Airport demo = Airport::demo();
    CHECK_MSG(vehicleReachProblem(demo).empty(), vehicleReachProblem(demo));
    // the fuel depot out on the grass, with no road to it
    for (auto& v : k.ap.vparks)
        if (v.kind == VP_DEPOT) for (auto& p : v.pts) p += Vec2{0, -100};
    std::string w = vehicleReachProblem(k.ap);
    CHECK_MSG(has(w, "FUEL DEPOT") && has(w, "DO THIS: DRAW A SERVICE ROAD"), w);
}

TEST(drive_bus_stops_are_apart) {
    // the four remote stands all use one ground gate: buses calling there at the same time get places of their own
    Tut2 k = tutorial2();
    Sim sim;
    sim.attach(&k.ap, "");
    sim.setOpen(true, true);   // the old way of starting: every stand occupied at once
    sim.speedIdx = 4;
    sim.update(0.1f);
    for (size_t i = 0; i < sim.offers.size(); i++) { int c = 0; if (sim.offerProblem((int)i, &c).empty()) sim.setOffer((int)i, true); }
    int together = 0, close = 0;
    for (int i = 0; i < 3600; i++) {
        sim.update(0.1f);
        for (size_t a = 0; a < sim.vehicles.size(); a++)
            for (size_t b = a + 1; b < sim.vehicles.size(); b++) {
                const SimVehicle &x = sim.vehicles[a], &y = sim.vehicles[b];
                if (x.kind != V_BUS || y.kind != V_BUS || !x.atPause || !y.atPause) continue;
                together++;
                if (dist(x.pos, y.pos) < 10) close++;
            }
    }
    CHECK_EQ(close, 0);
    printf("   (%d samples of two buses at the gate together)", together);
}

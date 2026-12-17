// test_edit.cpp - the airport is edited while it runs (the player goes to the design map, changes
// something and comes back): the aircraft, vehicles and passengers stay. Before, any change cleared
// them all and the day started again.
#include "kit.h"
#include "sim.h"
#include "test.h"
#include <fstream>
#include <set>

namespace {
void copyOps(const char* to) {
    std::ifstream in("tests/data/user_pier.apt.ops", std::ios::binary);
    std::ofstream out(to, std::ios::binary);
    out << in.rdbuf();
}
// the flights that are here or on their way (not gone, not only scheduled)
std::set<int> active(const Sim& sim) {
    std::set<int> s;
    for (auto& f : sim.flights)
        if (f.ph != Phase::Done && f.ph != Phase::Cancelled && f.ph != Phase::Scheduled) s.insert(f.id);
    return s;
}
int onStand(const Sim& sim) {
    int n = 0;
    for (auto& f : sim.flights) n += f.ph == Phase::Parked || f.ph == Phase::PushWait;
    return n;
}
void run(Sim& sim, int minutes) { for (int i = 0; i < minutes * 10; i++) sim.update(0.1f); }   // 60x: 6 s a step
}  // namespace

TEST(edit_keeps_aircraft_vehicles_and_passengers) {
    Airport ap;
    CHECK(ap.load("tests/data/user_pier.apt"));
    copyOps("build/edit_keep.apt.ops");
    Sim sim;
    sim.attach(&ap, "build/edit_keep.apt");
    sim.speedIdx = 4;
    run(sim, 150);
    std::set<int> before = active(sim);
    int parked = onStand(sim), inside = sim.paxCount().inside, veh = (int)sim.vehicles.size(), handled = sim.handled;
    CHECK_MSG(parked >= 10 && inside >= 300, TextFormat("a busy airport to edit: %d on stand, %d passengers inside", parked, inside));

    // 1. the terminal: an object inside moves half a metre
    PolyArea& t = ap.terminals[0];
    bool moved = false;
    for (auto& fl : t.floors)
        for (auto& it : fl.items)
            if (!moved && !itemOnWall(it.type) && !itemOpening(it.type) && !isGate(it.type)) { it.pos.x += 0.5f; moved = true; }
    CHECK(moved);
    sim.attach(&ap, "build/edit_keep.apt");
    std::set<int> afterT = active(sim);
    int insideT = sim.paxCount().inside;
    CHECK_MSG(afterT == before, TextFormat("flights before %d, after the terminal edit %d", (int)before.size(), (int)afterT.size()));
    CHECK_MSG(insideT >= inside * 95 / 100, TextFormat("passengers inside: %d before, %d after the terminal edit", inside, insideT));
    CHECK_EQ((int)sim.vehicles.size(), veh);

    // 2. the airfield: a stand that nobody uses is removed, the aircraft on the others stay
    int freeStand = -1;
    for (size_t i = 0; i < ap.stands.size() && freeStand < 0; i++) {
        bool used = false;
        for (auto& f : sim.flights) if (f.stand == ap.stands[i].id && f.ph != Phase::Done && f.ph != Phase::Cancelled) used = true;
        if (!used) freeStand = (int)i;
    }
    CHECK(freeStand >= 0);
    if (freeStand >= 0) ap.stands.erase(ap.stands.begin() + freeStand);
    ap.resolve();
    int parkedBefore = onStand(sim);
    sim.attach(&ap, "build/edit_keep.apt");
    CHECK_MSG(onStand(sim) >= parkedBefore, TextFormat("on stand: %d before, %d after removing a free stand", parkedBefore, onStand(sim)));
    int gone = 0;
    for (auto& f : sim.flights) if (before.count(f.id) && (f.ph == Phase::Done || f.ph == Phase::Cancelled)) gone++;
    CHECK_MSG(gone <= 3, TextFormat("%d flights went (only those taxiing out or taking off may)", gone));
    CHECK(sim.paxCount().inside >= inside * 90 / 100);
    CHECK_EQ((int)sim.vehicles.size(), veh);

    // 3. a vehicle park: its corner moves a little. The vehicles start again from their bays.
    if (!ap.vparks.empty()) {
        ap.vparks[0].pts[0].x += 0.2f;
        sim.attach(&ap, "build/edit_keep.apt");
        CHECK((int)sim.vehicles.size() >= veh - 2);
        CHECK(onStand(sim) >= parkedBefore - 1);
    }

    // and it goes on working: more turnarounds are finished
    run(sim, 90);
    CHECK_MSG(sim.handled > handled + 5, TextFormat("handled %d before the edits, %d an hour and a half later", handled, sim.handled));
    printf("\n        %d flights, %d on stand, %d passengers inside: all kept; handled %d -> %d after the edits",
           (int)before.size(), parked, inside, handled, sim.handled);
}

TEST(edit_moved_stand_keeps_its_aircraft) {
    // a stand with an aircraft on it is moved 5 m back: the aircraft moves with it
    Airport ap;
    CHECK(ap.load("tests/data/user_pier.apt"));
    copyOps("build/edit_move.apt.ops");
    Sim sim;
    sim.attach(&ap, "build/edit_move.apt");
    sim.speedIdx = 4;
    run(sim, 150);
    const Flight* f = nullptr;
    for (auto& g : sim.flights) if (g.ph == Phase::Parked && !f) f = &g;
    CHECK(f != nullptr);
    if (!f) return;
    int id = f->id, sid = f->stand;
    Stand* s = ap.findStand(sid);
    CHECK(s != nullptr);
    if (!s) return;
    s->pos = s->pos - s->nose() * 5.0f;
    sim.attach(&ap, "build/edit_move.apt");
    const Flight* g = sim.flightById(id);
    CHECK(g && g->ph == Phase::Parked && g->stand == sid);
    if (g) CHECK_MSG(dist(g->pose.pos, s->parkPos(g->ac->L)) < 0.01f, "the aircraft is at the stand's new place");
}

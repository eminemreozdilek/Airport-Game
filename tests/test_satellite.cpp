// test_satellite.cpp - a satellite terminal: no entrance of its own, joined to the main terminal by
// an airside connector (a people mover; a walkway tunnel when they are close). Departing passengers
// come in, check in and pass security in the main terminal, ride over and board in the satellite;
// arriving ones ride back to the belts and the doors.
#include "kit.h"
#include "sim.h"
#include "test.h"
#include "tut2.h"
#include <set>

using namespace kit;

namespace {
struct Sat {
    Tut2 k;
    int sat = -1, satGate = -1, connMain = -1, connSat = -1;
};
// Tutorial 2's airport with a satellite north of the remote apron: its ground gate takes the remote
// stands (apron buses), a seating area each side, the connector in the middle. The main terminal's
// connector stands in its secured ground floor, west end.
Sat satellite() {
    Sat s;
    s.k = tutorial2();
    Airport& ap = s.k.ap;
    s.sat = area(ap, EntType::Terminal, box(450, 320, 550, 360));
    floors(ap, s.sat, 1);
    zone(ap, s.sat, 0, TZoneType::Secured, box(450, 320, 550, 360));
    s.satGate = item(ap, s.sat, 0, ItemType::BusGate, {500, 320});
    item(ap, s.sat, 0, ItemType::SeatBlock, {475, 338}, 0);
    item(ap, s.sat, 0, ItemType::SeatBlock, {525, 338}, 0);
    s.connSat = item(ap, s.sat, 0, ItemType::Connector, {500, 352}, 270);
    s.connMain = item(ap, s.k.term, 0, ItemType::Connector, {-140, 316}, 90);
    for (int sid : s.k.remoteStands) link(ap, s.sat, 0, s.satGate, sid);
    return s;
}
int termIndex(const Airport& ap, int id) {
    for (size_t i = 0; i < ap.terminals.size(); i++) if (ap.terminals[i].id == id) return (int)i;
    return -1;
}
}  // namespace

TEST(satellite_has_no_door_problem_and_its_stands_board_there) {
    Sat s = satellite();
    TermNav& sn = nav(s.k.ap, s.sat);
    CHECK_EQ((int)sn.conns.size(), 1);
    CHECK_EQ((int)sn.doors.size(), 0);
    for (auto& is : sn.issues) CHECK_MSG(is.kind != NI_NODOOR, is.text);   // a satellite needs no entrance
    int linked = 0;
    for (int sid : s.k.remoteStands) {
        const TermItem* g = s.k.ap.gateOfStand(*s.k.ap.findStand(sid));
        if (g && g->id == s.satGate) linked++;
    }
    CHECK_EQ(linked, (int)s.k.remoteStands.size());
    // without its connector the satellite is a terminal without an entrance again
    Airport ap = s.k.ap;
    PolyArea& t = term(ap, s.sat);
    t.floors[0].items.erase(std::remove_if(t.floors[0].items.begin(), t.floors[0].items.end(),
                                           [&](const TermItem& it) { return it.type == ItemType::Connector; }), t.floors[0].items.end());
    bool noDoor = false;
    for (auto& is : nav(ap, s.sat).issues) if (is.kind == NI_NODOOR) noDoor = true;
    CHECK(noDoor);
}

TEST(satellite_passengers_ride_over_and_back) {
    Sat s = satellite();
    Sim sim;
    sim.attach(&s.k.ap, "");
    sim.setOpen(true, true);
    sim.speedIdx = 4;
    sim.update(0.1f);
    for (size_t i = 0; i < sim.offers.size(); i++) {   // contracts until every stand has flights
        int conf = 0;
        if (!sim.offers[i].active && sim.offerProblem((int)i, &conf).empty() && conf == 0) sim.setOffer((int)i, true);
    }
    const int satIdx = termIndex(s.k.ap, s.sat), mainIdx = termIndex(s.k.ap, s.k.term);
    std::set<int> remote(s.k.remoteStands.begin(), s.k.remoteStands.end());
    int seenLand = 0, riders = 0, maxRiders = 0;
    std::set<int> boardedSat;
    for (int i = 0; i < 4800; i++) {   // eight hours at x60
        sim.update(0.1f);
        for (auto& f : sim.flights) {
            if (!remote.count(f.stand) || f.gateTerm != satIdx) continue;
            if (f.landTerm == mainIdx) seenLand++;
            if (f.paxGate > 0 && f.paxGate > f.paxPre) boardedSat.insert(f.id);
        }
        if (i % 50 == 0) {
            std::vector<SimPerson> people;
            int hiddenNow = sim.paxCount().inside;
            sim.people(people);   // (riders are hidden: inside the train or the tunnel)
            int shown = 0;
            for (auto& p : people) if (p.pax >= 0) shown++;
            riders = std::max(0, hiddenNow - shown);
            maxRiders = std::max(maxRiders, riders);
        }
    }
    CHECK_MSG(seenLand > 0, "the satellite's flights use the main terminal as their landside one");
    CHECK_MSG(boardedSat.size() >= 3, TextFormat("%d satellite departures boarded passengers who came in through the main terminal", (int)boardedSat.size()));
    CHECK_MSG(maxRiders > 0, "somebody was seen riding the connector");
    CHECK_EQ(sim.trapped, 0);
    std::string warn = sim.paxWarning();
    CHECK_MSG(warn.empty(), warn);
    CHECK_MSG(sim.missedPax <= 5, TextFormat("%d passengers missed their flight", sim.missedPax));
    s.k.ap.save("build/satellite.apt");   // to look at: --load build/satellite.apt
    printf("\n        %d satellite departures boarded, up to %d riding at once, handled %d; %s", (int)boardedSat.size(), maxRiders, sim.handled,
           sim.paxDump().substr(0, 120).c_str());
}

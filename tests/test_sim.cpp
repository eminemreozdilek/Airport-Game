// test_sim.cpp - the operations on the demo airport: aircraft come and go, passengers find their way.
#include "kit.h"
#include "sim.h"
#include "test.h"
#include <algorithm>

TEST(sim_demo_airport_runs) {
    Airport ap = Airport::demo();
    CHECK_MSG(navFor(ap.terminals[0]).issues.empty(), kit::issues(navFor(ap.terminals[0])));
    Sim sim;
    sim.attach(&ap, "");
    sim.setOpen(true, true);   // the old way of starting: every stand occupied at once
    sim.speedIdx = 4;
    for (int i = 0; i < 2400; i++) sim.update(0.1f);   // four hours
    CHECK(sim.handled > 5);
    CHECK_EQ(sim.trapped, 0);
    CHECK_EQ(sim.secBreaches, 0);
    PaxCount pc = sim.paxCount();
    CHECK(pc.inside > 0);
}

TEST(sim_stuck_passenger_explains) {
    // the demo airport with the stairs and the lift taken off the upper floor: the floors are no
    // longer joined, the passengers say why and what to build
    Airport ap = Airport::demo();
    PolyArea& t = ap.terminals[0];
    auto& up = t.floors[1].items;
    up.erase(std::remove_if(up.begin(), up.end(), [](const TermItem& i) { return isFloorLink(i.type); }), up.end());
    ap.resolve();
    TermNav& nav = navFor(t);
    CHECK(nav.orphans.size() >= 4);
    Sim sim;
    sim.attach(&ap, "");
    sim.setOpen(true, true);   // the old way of starting: every stand occupied at once
    sim.speedIdx = 4;
    for (int i = 0; i < 1200; i++) sim.update(0.1f);
    std::string w = sim.paxWarning();
    CHECK_MSG(has(w, "DO THIS"), w);
    // LINKFLOORS puts them back
    CHECK(addMissingFloorLinkEnds(ap, t) >= 4);
    ap.resolve();
    CHECK_MSG(navFor(t).issues.empty(), kit::issues(navFor(t)));
}

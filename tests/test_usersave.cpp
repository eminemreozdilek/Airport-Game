// test_usersave.cpp - the save that started this: a two-floor terminal whose escalators and lifts
// all stand on the ground floor with nothing above them (tests/data/two_floors_unjoined.apt).
// Nobody reached the jetway gates upstairs and arriving passengers could not get down to the belts
// and out. The walking grid must say so, say what to do, and LINKFLOORS must fix it.
#include "kit.h"
#include "sim.h"
#include "test.h"

namespace {
const char* kSave = "tests/data/two_floors_unjoined.apt";
}

TEST(usersave_loads) {
    Airport ap;
    CHECK(ap.load(kSave));
    CHECK_EQ((int)ap.terminals.size(), 1);
    CHECK_EQ((int)ap.terminals[0].floors.size(), 2);
    CHECK_EQ((int)ap.stands.size(), 20);
}

TEST(usersave_floors_were_not_joined) {
    Airport ap;
    ap.load(kSave);
    TermNav& nav = navFor(ap.terminals[0]);
    int joins = 0;
    for (auto& L : nav.links) if (L.kind != 2) joins++;
    CHECK_EQ(joins, 0);                       // the cause: not one stair, escalator or lift joins F0 and F1
    CHECK_EQ((int)nav.orphans.size(), 14);    // 6 escalators + 8 lifts, all on the ground floor only
    int gateIn = 0, gateOut = 0, told = 0;
    for (auto& is : nav.issues) {
        if (is.kind == NI_GATE_IN) gateIn++;
        if (is.kind == NI_GATE_OUT) gateOut++;
        if ((is.kind == NI_GATE_IN || is.kind == NI_GATE_OUT) && has(is.text, "NOT JOINED") && has(is.text, "LINKFLOORS")) told++;
    }
    CHECK_EQ(gateIn, 11);                     // every jetway gate upstairs ...
    CHECK_EQ(gateOut, 11);                    // ... both ways
    CHECK_EQ(told, 22);                       // and every message says why and what to do
    CHECK(nav.issues[0].kind == NI_FLOORLINK);   // the cause is listed first
}

TEST(usersave_linkfloors_fixes_it) {
    Airport ap;
    ap.load(kSave);
    PolyArea& t = ap.terminals[0];
    CHECK_EQ(addMissingFloorLinkEnds(ap, t), 14);
    ap.resolve();
    TermNav& nav = navFor(t);
    int joins = 0;
    for (auto& L : nav.links) if (L.kind != 2) joins++;
    CHECK_EQ(joins, 14);
    CHECK_MSG(nav.issues.empty(), kit::issues(nav));
    CHECK_EQ(nav.secLeaks, 0);
    // and it survives saving
    std::string tmp = "build/usersave_fixed.apt";
    CHECK(ap.save(tmp));
    Airport back;
    CHECK(back.load(tmp));
    CHECK(navFor(back.terminals[0]).issues.empty());
}

TEST(usersave_bus_stands_have_no_ground_gate) {
    // the second thing wrong in that save: nine remote stands, but no ground gate on the ground floor
    Airport ap;
    ap.load(kSave);
    int noGate = 0, bus = 0;
    for (auto& s : ap.stands) {
        if (s.boarding == Boarding::Bus) bus++;
        if (s.use == 0 && !ap.gateOfStand(s)) noGate++;
    }
    CHECK_EQ(bus, 9);
    CHECK_EQ(noGate, 9);
    CHECK_EQ(ap.busGateCount(), 0);
}

TEST(usersave_passengers_get_stuck_and_are_told_why) {
    Airport ap;
    ap.load(kSave);
    Sim sim;
    sim.attach(&ap, "");
    sim.setOpen(true, true);   // the old way of starting: every stand occupied at once
    sim.speedIdx = 4;
    std::string warn;
    for (int i = 0; i < 1500; i++) sim.update(0.1f);   // 2.5 hours
    warn = sim.paxWarning();
    CHECK_MSG(has(warn, "DO THIS") && (has(warn, "LINKFLOORS") || has(warn, "NOT JOINED")), warn);
}

TEST(usersave_fixed_runs_without_trapped_passengers) {
    Airport ap;
    ap.load(kSave);
    addMissingFloorLinkEnds(ap, ap.terminals[0]);
    ap.resolve();
    Sim sim;
    sim.attach(&ap, "");
    sim.setOpen(true, true);   // the old way of starting: every stand occupied at once
    sim.speedIdx = 4;
    for (int i = 0; i < 2400; i++) sim.update(0.1f);   // 4 hours
    CHECK_EQ(sim.trapped, 0);
    CHECK_EQ(sim.secBreaches, 0);
    CHECK(sim.handled > 0);
    std::string warn = sim.paxWarning();
    CHECK_MSG(!has(warn, "CANNOT FIND A WAY"), warn);
}

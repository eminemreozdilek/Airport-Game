// test_tut2.cpp - the airport of TUTORIAL 2 (tut2.h), built from the points the tutorial asks to
// click: it must be a working airport - two runways, four jetway stands, three floors, four remote
// stands - with no design problem, and once the contracts are signed every stand must be in use and
// every passenger must find the way.
#include "kit.h"
#include "sim.h"
#include "test.h"
#include "tut2.h"
#include <cstring>
#include <set>

using namespace kit;

namespace {
// Distinct airline stands with a flight today.
int standsInUse(const Sim& sim) {
    std::set<int> used;
    for (auto& f : sim.flights) if (f.airline >= 0 && f.stand >= 0 && f.ph != Phase::Cancelled) used.insert(f.stand);
    return (int)used.size();
}
// Signs contracts, the way the COO page lets the player: an available one without problem and
// without slots that find no stand, until every stand has flights (or nothing more can be signed).
void signUntilFull(Sim& sim, int stands) {
    for (int round = 0; round < 40 && standsInUse(sim) < stands; round++) {
        bool any = false;
        for (size_t i = 0; i < sim.offers.size() && standsInUse(sim) < stands; i++) {
            if (sim.offers[i].active) continue;
            int conf = 0;
            if (!sim.offerProblem((int)i, &conf).empty() || conf > 0) continue;
            sim.setOffer((int)i, true);
            any = true;
        }
        if (!any) break;
    }
}
}  // namespace

TEST(tut2_layout_is_what_was_asked_for) {
    Tut2 k = tutorial2();
    Airport& ap = k.ap;
    CHECK_EQ((int)ap.runways.size(), 2);
    CHECK_EQ((int)ap.stands.size(), 8);
    int jet = 0, bus = 0;
    for (auto& s : ap.stands) {
        CHECK(s.apronId >= 0);
        if (s.boarding == Boarding::Jetway) jet++;
        if (s.boarding == Boarding::Bus) bus++;
        CHECK_MSG(ap.gateOfStand(s) != nullptr, "stand " + s.name + " has no gate");
    }
    CHECK_EQ(jet, 4);
    CHECK_EQ(bus, 4);
    CHECK_EQ((int)term(ap, k.term).floors.size(), 3);
    // the remote stands are far out, the jetway stands right at the building
    for (int sid : k.remoteStands) CHECK(ap.standGap(*ap.findStand(sid)) > 150);
    for (int sid : k.jetStands) CHECK(ap.standGap(*ap.findStand(sid)) <= kJetwayMaxGap);
    // every stand is on the taxi network: a path ends at its entrance
    for (auto& s : ap.stands) {
        bool linked = false;
        for (auto& p : ap.paths)
            if ((p.start.type == AnchorType::StandEntry && p.start.ref == s.id) || (p.end.type == AnchorType::StandEntry && p.end.ref == s.id)) linked = true;
        CHECK_MSG(linked, "stand " + s.name + " has no taxi path");
    }
    int open = 0;
    for (auto& p : ap.paths) open += !ap.endAttached(p, true) + !ap.endAttached(p, false);
    CHECK_EQ(open, 0);   // every path end is attached: the design guide has nothing to say
}

TEST(tut2_terminal_has_no_problems) {
    Tut2 k = tutorial2();
    TermNav& nav = kit::nav(k.ap, k.term);
    CHECK_MSG(nav.issues.empty(), issues(nav));
    CHECK_EQ(nav.secLeaks, 0);
    int joins = 0;
    for (auto& L : nav.links) if (L.kind != 2) joins++;
    CHECK_EQ(joins, 2);   // F0-F1 and F1-F2
    CHECK_EQ((int)nav.gates.size(), 6);
    for (auto& is : term(k.ap, k.term).floors[2].items)
        if (is.type == ItemType::Gate) CHECK(nav.gate(is.id) && nav.gate(is.id)->zone == PaxZone::Intl);
}

TEST(tut2_two_stands_take_international_flights) {
    // stand 4 at the international zone only, stand 3 by its bridge to both floors
    Tut2 k = tutorial2();
    int intl = 0, both = 0;
    for (auto& s : k.ap.stands) {
        int m = k.ap.standServes(s);
        if (m & 2) intl++;
        if (m == 3) both++;
    }
    CHECK_EQ(intl, 2);
    CHECK_EQ(both, 1);
    CHECK_EQ(k.ap.findStand(k.jetStands[2])->bridgeUse, (int)BU_DOM_INTL);
}

TEST(tut2_every_offer_class_can_be_signed) {
    Tut2 k = tutorial2();
    Sim sim;
    sim.attach(&k.ap, "");
    sim.setOpen(true, true);   // the old way of starting: every stand occupied at once
    // a domestic and an international code C contract both fit
    int dom = jetOffer(sim, false), intl = jetOffer(sim, true);
    CHECK(dom >= 0 && intl >= 0);
}

TEST(tut2_signed_one_by_one_nobody_left_behind) {
    // the way the tutorial signs them: one contract after the other, the first in the list that can
    // be signed, until there are forty flights a day
    Tut2 k = tutorial2();
    Sim sim;
    sim.attach(&k.ap, "");
    sim.setOpen(true, true);   // the old way of starting: every stand occupied at once
    for (size_t i = 0; i < sim.offers.size(); i++) sim.setOffer((int)i, false);
    sim.speedIdx = 4;
    sim.update(0.1f);
    int perDay = 0;
    for (int round = 0; round < 30 && perDay < 40; round++) {
        int pick = -1;
        for (size_t i = 0; i < sim.offers.size() && pick < 0; i++) {
            int c = 0;
            if (!sim.offers[i].active && sim.offerProblem((int)i, &c).empty() && c == 0) pick = (int)i;
        }
        if (pick < 0) break;
        sim.setOffer(pick, true);
        perDay += sim.offers[pick].perDay;
    }
    CHECK(perDay >= 40);
    for (int i = 0; i < 4800; i++) sim.update(0.1f);   // eight hours
    CHECK_EQ(sim.missedPax, 0);
    CHECK_EQ(sim.trapped, 0);
    CHECK_MSG(sim.handled >= 10, std::to_string(sim.handled) + " handled");
}

TEST(tut2_fully_used_after_signing) {
    Tut2 k = tutorial2();
    Sim sim;
    sim.attach(&k.ap, "");
    sim.setOpen(true, true);   // the old way of starting: every stand occupied at once
    sim.speedIdx = 4;
    sim.update(0.1f);   // the day is planned
    signUntilFull(sim, 8);
    CHECK_EQ(standsInUse(sim), 8);
}

TEST(tut2_a_busy_morning_without_trapped_passengers) {
    Tut2 k = tutorial2();
    Sim sim;
    sim.attach(&k.ap, "");
    sim.setOpen(true, true);   // the old way of starting: every stand occupied at once
    sim.speedIdx = 4;
    sim.update(0.1f);
    signUntilFull(sim, 8);
    std::set<int> used;   // every stand has aircraft during the morning (a stand's last one may be gone by noon)
    for (int i = 0; i < 3600; i++) {   // six hours at x60
        sim.update(0.1f);
        for (auto& f : sim.flights) if (f.airline >= 0 && f.stand >= 0 && f.ph >= Phase::Rollout && f.ph != Phase::Cancelled) used.insert(f.stand);
    }
    CHECK_EQ((int)used.size(), 8);
    CHECK(sim.handled >= 8);
    CHECK_EQ(sim.trapped, 0);
    CHECK_EQ(sim.secBreaches, 0);
    CHECK_EQ(sim.borderBreaches, 0);
    CHECK_EQ(sim.missedPax, 0);   // nobody left behind: every bus and stair truck got to its aircraft
    std::string warn = sim.paxWarning();
    CHECK_MSG(warn.empty(), warn);
    printf("\n        %s", sim.paxDump().c_str());
}

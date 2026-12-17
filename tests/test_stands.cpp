// test_stands.cpp - stand sizes and where the aircraft stops, and bridges to two floors: departures
// and arrivals on different floors (either way round), or domestic and international flights through
// one gate each.
#include "kit.h"
#include "sim.h"
#include "test.h"
#include "tut2.h"
#include <cstring>

using namespace kit;

TEST(stand_code_follows_the_size) {
    CHECK_EQ(standCodeForSize(42, 45), 'C');
    CHECK_EQ(standCodeForSize(60, 62), 'D');
    CHECK_EQ(standCodeForSize(50, 50), 'C');
    CHECK_EQ(standCodeForSize(100, 100), 'F');
    CHECK_EQ(standCodeForSize(15, 15), 'A');
}

TEST(stand_aircraft_stops_at_the_front) {
    Stand s;
    s.pos = {0, 0};
    s.rot = kPi / 2;   // nose north
    s.width = 88;
    s.length = 82;     // a code F stand
    const AircraftInfo* a320 = aircraftById("A320");
    Vec2 p = s.parkPos(a320->L);
    CHECK(fabsf(p.x) < 0.01f);
    CHECK(fabsf((p.y + a320->L * 0.5f) - (s.length * 0.5f - 10.0f)) < 0.01f);   // nose 10 m short of the front edge
    s.length = 44;      // 6.4 m to spare: all of it in front of the nose, the tail at the entrance
    CHECK_MSG(fabsf((s.parkPos(a320->L).y + a320->L * 0.5f) - (s.length * 0.5f - 6.4f)) < 0.01f, TextFormat("L %.2f nose at %.2f", a320->L, s.parkPos(a320->L).y + a320->L * 0.5f));
    s.length = 38.6f;   // exactly fits: 1 m in front, the tail at the entrance
    CHECK(fabsf(s.parkPos(a320->L).y - a320->L * 0.5f - (s.length * 0.5f - 1.0f)) < 0.01f || fabsf(s.parkPos(a320->L).y + a320->L * 0.5f - (s.length * 0.5f - 1.0f)) < 0.01f);
    // a small aircraft (under 25 m) stops 5 m short
    const AircraftInfo* small = aircraftById("DHC6");
    s.length = 40;
    if (small) CHECK(fabsf((s.parkPos(small->L).y + small->L * 0.5f) - (s.length * 0.5f - 5.0f)) < 0.01f);
    // the standard sizes leave 10 m in front of the longest type of each code
    float w, l;
    standSizeForCode('C', w, l);
    CHECK(l >= aircraftById("A321")->L + 10);
    standSizeForCode('E', w, l);
    CHECK(l >= aircraftById("B779")->L + 10);
    standSizeForCode('F', w, l);
    CHECK(l >= aircraftById("A388")->L + 10);
}

TEST(stand_big_stand_keeps_the_jetway_short) {
    // the same jetway stand drawn as a code F stand: the A320 on it still has its door near the gate
    Tut2 k = tutorial2();
    Stand* s = k.ap.findStand(k.jetStands[0]);
    const AircraftInfo* a320 = aircraftById("A320");
    JetGeom g1 = jetGeom(k.ap, *s, a320);
    Vec2 front = s->front();
    s->width = 42;
    s->length = 82;
    s->pos = front - s->nose() * 41.0f;   // grown backwards: the front edge stays at the terminal
    k.ap.resolve();
    CHECK(s->boarding == Boarding::Jetway);
    JetGeom g2 = jetGeom(k.ap, *s, a320);
    CHECK(g1.ok && g2.ok);
    CHECK(fabsf(dist(g1.door, g1.gate) - dist(g2.door, g2.gate)) < 3.0f);
}

namespace {
// The tutorial airport with a second, domestic jetway gate on F1 at the bridge of the international
// stand 3 (its F2 gate is in the international zone).
struct Dual {
    Tut2 k;
    int stand = -1, gDom = -1, gIntl = -1;
};
Dual dual() {
    Dual d;
    d.k = tutorial2();   // the tutorial airport has it: stand 3's bridge to F1 (domestic) and F2 (international)
    d.stand = d.k.jetStands[2];
    d.gIntl = d.k.gatesF2[0];
    d.gDom = d.k.gateDual;
    return d;
}
}  // namespace

TEST(bridge_one_gate_of_each_zone_becomes_domestic_international) {
    Dual d = dual();
    const Stand* s = d.k.ap.findStand(d.stand);
    CHECK(s->boarding == Boarding::Jetway);
    CHECK(s->gate2Id >= 0);
    CHECK_EQ(s->bridgeUse, (int)BU_DOM_INTL);
    CHECK_EQ(d.k.ap.standServes(*s), 3);
    CHECK(d.k.ap.bridgeProblem(*s).empty());
    CHECK_EQ(d.k.ap.gateOfStand(*s, nullptr, nullptr, false, 1)->id, d.gIntl);
    CHECK_EQ(d.k.ap.gateOfStand(*s, nullptr, nullptr, true, 1)->id, d.gIntl);
    CHECK_EQ(d.k.ap.gateOfStand(*s, nullptr, nullptr, false, 0)->id, d.gDom);
    CHECK_EQ(d.k.ap.gateOfStand(*s, nullptr, nullptr, true, 0)->id, d.gDom);
    // both gates board: neither is arrivals-only
    TermNav& nav = kit::nav(d.k.ap, d.k.term);
    CHECK(nav.gate(d.gDom) && !nav.gate(d.gDom)->arrOnly);
    CHECK(nav.gate(d.gIntl) && !nav.gate(d.gIntl)->arrOnly);
    CHECK_MSG(nav.issues.empty(), issues(nav));
}

TEST(bridge_arrivals_and_departures_either_way_round) {
    Dual d = dual();
    Stand* s = d.k.ap.findStand(d.stand);
    s->bridgeUse = BU_DEP_UP;   // F2 (upper) boards, F1 takes the arrivals
    d.k.ap.resolve();
    CHECK_EQ(d.k.ap.gateOfStand(*s)->id, d.gIntl);
    CHECK_EQ(d.k.ap.gateOfStand(*s, nullptr, nullptr, true)->id, d.gDom);
    CHECK_EQ(d.k.ap.standServes(*s), 2);   // its departures leave from the international zone
    CHECK(kit::findItem(d.k.ap, d.gDom)->use == 1);   // arrivals only
    s->bridgeUse = BU_DEP_DOWN;   // boarding below, arrivals above
    d.k.ap.resolve();
    CHECK_EQ(d.k.ap.gateOfStand(*s)->id, d.gDom);
    CHECK_EQ(d.k.ap.gateOfStand(*s, nullptr, nullptr, true)->id, d.gIntl);
    CHECK(kit::findItem(d.k.ap, d.gIntl)->use == 1);
}

TEST(bridge_domestic_international_needs_one_of_each) {
    Dual d = dual();
    Stand* s = d.k.ap.findStand(d.stand);
    // the upper gate moved into the domestic (secured) part of F2: both gates domestic now
    int g2dom = item(d.k.ap, d.k.term, 2, ItemType::Gate, {-10, 300});
    s->gateId = d.gDom;
    s->gate2Id = g2dom;
    s->bridgeUse = BU_DOM_INTL;
    d.k.ap.resolve();
    CHECK_EQ(s->gate2Id, g2dom);
    std::string p = d.k.ap.bridgeProblem(*s);
    CHECK_MSG(has(p, "NEEDS ONE GATE IN AN INTERNATIONAL ZONE") && has(p, "ARE DOMESTIC"), p);
    CHECK_EQ(d.k.ap.standServes(*s), 1);   // it takes domestic flights only, until fixed
}

TEST(bridge_use_is_saved) {
    Dual d = dual();
    d.k.ap.findStand(d.stand)->bridgeUse = BU_DEP_DOWN;
    CHECK(d.k.ap.save("build/bridge.apt"));
    Airport b;
    CHECK(b.load("build/bridge.apt"));
    CHECK_EQ(b.findStand(d.stand)->bridgeUse, (int)BU_DEP_DOWN);
    CHECK_EQ(b.findStand(d.stand)->gate2Id, d.k.ap.findStand(d.stand)->gate2Id);
}

TEST(bridge_domestic_international_stand_takes_both_kinds_of_flight) {
    Dual d = dual();
    Sim sim;
    sim.attach(&d.k.ap, "");
    sim.setOpen(true, true);   // the old way of starting: every stand occupied at once
    sim.speedIdx = 4;
    sim.update(0.1f);
    int intl = jetOffer(sim, true);
    CHECK(intl >= 0);
    for (size_t i = 0; i < sim.offers.size(); i++) sim.setOffer((int)i, (int)i == intl);
    // domestic contracts, until one of them is planned on the dual stand within the next hours (the
    // planner puts the first ones on the other jet stands)
    int dom = -1;
    for (size_t i = 0; i < sim.offers.size() && dom < 0; i++) {
        const AircraftInfo* a = aircraftById(sim.offers[i].type);
        int conf = 0;
        if (!a || a->kind != 'n' || a->code != 'C' || sim.offers[i].intl || !sim.offerProblem((int)i, &conf).empty() || conf > 0) continue;
        sim.setOffer((int)i, true);
        for (auto& f : sim.flights)
            if (f.offer == (int)i && f.stand == d.stand && f.sta < sim.now + 5 * 3600) dom = (int)i;
    }
    CHECK(dom >= 0);
    bool sawDom = false, sawIntl = false;
    for (int i = 0; i < 3600; i++) {   // six hours
        sim.update(0.1f);
        for (auto& f : sim.flights) {
            if (f.stand != d.stand || f.ph != Phase::Parked || f.gateItem < 0) continue;
            bool isIntl = sim.offers[f.offer].intl;
            if (isIntl) { sawIntl = true; CHECK_EQ(f.gateItem, d.gIntl); }
            else { sawDom = true; CHECK_EQ(f.gateItem, d.gDom); }
        }
    }
    CHECK(sawDom);
    CHECK(sawIntl);
    CHECK_EQ(sim.trapped, 0);
    CHECK_EQ(sim.borderBreaches, 0);
    CHECK_EQ(sim.secBreaches, 0);
}

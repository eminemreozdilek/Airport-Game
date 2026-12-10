// test_nav.cpp - the walking grid: who gets where, and what it says when somebody cannot.
// The scenarios include the ways between floors and zones: an escalator that joins the secured zones
// of two floors (arrivals leave by the one-way exit of whichever floor has it), free zone to free
// zone, international zone to international zone, and the stairs that would let people skip a check.
#include "kit.h"
#include "test.h"
#include <algorithm>

using namespace kit;

namespace {
bool gateIn(TermNav& nav, int gateItem) {
    const NavGate* g = nav.gate(gateItem);
    if (!g) return false;
    int rg = nav.regionAt(g->floor, g->inside);
    for (auto& e : nav.doors) if (nav.reach(nav.regionAt(e.floor, e.inside), rg)) return true;
    return false;
}
bool gateOut(TermNav& nav, int gateItem) {
    const NavGate* g = nav.gate(gateItem);
    if (!g) return false;
    int rg = nav.regionAt(g->floor, g->inside);
    for (auto& e : nav.doors) if (nav.reach(rg, nav.regionAt(e.floor, e.inside))) return true;
    return false;
}
const NavIssue* issueOf(TermNav& nav, int kind) {
    for (auto& is : nav.issues) if (is.kind == kind) return &is;
    return nullptr;
}
}  // namespace

TEST(nav_simple_terminal_has_no_problems) {
    Simple k = simpleTerminal();
    TermNav& nav = kit::nav(k.ap, k.term);
    CHECK_MSG(nav.issues.empty(), issues(nav));
    CHECK(gateIn(nav, k.gate));
    CHECK(gateOut(nav, k.gate));
    CHECK_EQ(nav.secLeaks, 0);
}

TEST(nav_no_security_lane_says_where_to_put_one) {
    Simple k = simpleTerminal(false, true, true);
    TermNav& nav = kit::nav(k.ap, k.term);
    const NavIssue* is = issueOf(nav, NI_GATE_IN);
    CHECK_MSG(is != nullptr, issues(nav));
    if (!is) return;
    CHECK_MSG(has(is->text, "NO SECURITY LANE LEADS FROM THE FREE ZONE INTO THE SECURED ZONE"), is->text);
    CHECK_MSG(has(is->text, "DO THIS: PUT A SECURITY LANE INTO THE WALL"), is->text);
    CHECK_MSG(has(is->text, ",20"), is->text);   // the spot: on the wall at y = 20
    // and the spot itself, from whyNot
    const NavGate* g = nav.gate(k.gate);
    std::vector<int> doors;
    for (auto& e : nav.doors) doors.push_back(nav.regionAt(e.floor, e.inside));
    Vec2 at;
    int atF = -2;
    std::string w = nav.whyNot(doors, {nav.regionAt(g->floor, g->inside)}, &at, &atF);
    CHECK_EQ(atF, 0);
    CHECK(fabsf(at.y - 20) < 2.5f);
}

TEST(nav_no_exit_says_put_a_one_way_exit) {
    Simple k = simpleTerminal(true, false, true);
    TermNav& nav = kit::nav(k.ap, k.term);
    const NavIssue* is = issueOf(nav, NI_GATE_OUT);
    CHECK_MSG(is != nullptr, issues(nav));
    if (is) CHECK_MSG(has(is->text, "NO ONE-WAY EXIT LEADS FROM THE SECURED ZONE BACK TO THE FREE ZONE") && has(is->text, "DO THIS: PUT A ONE-WAY EXIT"), is->text);
    CHECK(gateIn(nav, k.gate));
    CHECK(!gateOut(nav, k.gate));
}

TEST(nav_gap_in_the_wall_is_a_security_leak) {
    Simple k = simpleTerminal();
    PolyArea& t = term(k.ap, k.term);
    for (auto& w : t.floors[0].walls) if (w.id == k.wall) w.pts = {{0, 20}, {85, 20}};   // 15 m of wall missing
    TermNav& nav = kit::nav(k.ap, k.term);
    const NavIssue* is = issueOf(nav, NI_LEAK);
    CHECK_MSG(is != nullptr, issues(nav));
    if (is) CHECK_MSG(has(is->text, "SECURITY LEAK ON F0 GROUND") && has(is->text, "DO THIS: CLOSE THE GAP WITH A WALL"), is->text);
    CHECK_EQ(nav.secLeaks, 1);
}

TEST(nav_belt_closed_off_says_put_a_door) {
    Simple k = simpleTerminal(true, true, false);
    // a belt in a room of the secured strip that has no door
    wall(k.ap, k.term, 0, {{64, 0}, {64, 18}, {98, 18}, {98, 0}});
    item(k.ap, k.term, 0, ItemType::Baggage, {81, 9}, 90);
    TermNav& nav = kit::nav(k.ap, k.term);
    const NavIssue* is = issueOf(nav, NI_GATE_BELT);
    CHECK_MSG(is != nullptr, issues(nav));
    if (is) CHECK_MSG(has(is->text, "TWO PARTS OF THE SECURED ZONE") && has(is->text, "PUT A DOOR"), is->text);
}

TEST(nav_no_entrance_door) {
    Airport ap;
    int t = area(ap, EntType::Terminal, box(0, 0, 50, 30));
    floors(ap, t, 1);
    TermNav& nav = kit::nav(ap, t);
    const NavIssue* is = issueOf(nav, NI_NODOOR);
    CHECK(is != nullptr);
    if (is) CHECK(has(is->text, "DO THIS: PUT AN ENTRANCE DOOR"));
}

// ---- two floors

namespace {
// F0: landside hall north (entrance), security wall at y = 20, secured strip south with the belt.
// F1: everything secured, the jetway gate in the south wall.
// options: where the escalator stands, and where the one-way exit is.
struct TwoFloor {
    Airport ap;
    int term = -1, gate = -1, esc = -1;
};
TwoFloor twoFloor(Vec2 escAt, bool exitOnF0, bool securityOnF0 = true, bool upstairsAllSecured = true) {
    TwoFloor k;
    Airport& ap = k.ap;
    k.term = area(ap, EntType::Terminal, box(0, 0, 120, 40));
    floors(ap, k.term, 2);
    zone(ap, k.term, 0, TZoneType::Secured, box(0, 0, 120, 20));
    wall(ap, k.term, 0, {{0, 20}, {120, 20}});
    item(ap, k.term, 0, ItemType::Entrance, {60, 40});
    if (securityOnF0) item(ap, k.term, 0, ItemType::Security, {40, 20});
    if (exitOnF0) item(ap, k.term, 0, ItemType::ExitDoor, {80, 20});
    item(ap, k.term, 0, ItemType::Baggage, {100, 10}, 90);
    if (upstairsAllSecured) zone(ap, k.term, 1, TZoneType::Secured, box(0, 0, 120, 40));
    else {   // upstairs like downstairs: free hall north, secured south behind a wall
        zone(ap, k.term, 1, TZoneType::Secured, box(0, 0, 120, 20));
        wall(ap, k.term, 1, {{0, 20}, {120, 20}});
    }
    k.gate = item(ap, k.term, 1, ItemType::Gate, {20, 0});
    k.esc = item(ap, k.term, 0, ItemType::Escalator, escAt, 0);   // its F1 end comes with it
    return k;
}
}  // namespace

TEST(nav_escalator_joins_two_secured_zones_exit_downstairs) {
    // departing: entrance -> security (F0) -> escalator in the secured strip -> gate upstairs
    // arriving:  gate (F1) -> escalator down -> belt -> one-way exit on F0 -> entrance
    TwoFloor k = twoFloor({60, 10}, true);
    TermNav& nav = kit::nav(k.ap, k.term);
    CHECK_MSG(nav.issues.empty(), issues(nav));
    CHECK(gateIn(nav, k.gate));
    CHECK(gateOut(nav, k.gate));
}

TEST(nav_secured_upstairs_exit_upstairs_free_escalator_down) {
    // F1 has its own free hall and one-way exit; a second escalator joins the two free halls:
    // arrivals may leave the secured zone upstairs and go down in the free zone
    TwoFloor k = twoFloor({60, 10}, false, true, false);
    item(k.ap, k.term, 1, ItemType::ExitDoor, {90, 20});
    item(k.ap, k.term, 0, ItemType::Escalator, {30, 32}, 0);   // free hall F0 <-> free hall F1
    TermNav& nav = kit::nav(k.ap, k.term);
    CHECK(gateIn(nav, k.gate));
    CHECK(gateOut(nav, k.gate));
    // the belts are downstairs in the secured strip, which they cannot reach any more once out:
    // they must find them before the exit. Here the secured escalator still takes them down first.
    CHECK_EQ(nav.secLeaks, 0);
}

TEST(nav_free_to_free_escalator_then_security_upstairs) {
    // no security on the ground floor: people go up in the free zone and pass security on F1
    TwoFloor k = twoFloor({60, 32}, true, false, false);
    item(k.ap, k.term, 1, ItemType::Security, {50, 20});
    TermNav& nav = kit::nav(k.ap, k.term);
    CHECK(gateIn(nav, k.gate));
    CHECK_EQ(nav.secLeaks, 0);
}

TEST(nav_escalator_from_free_into_secured_is_a_leak) {
    // the escalator stands in the free hall of F0, its upper end in the all-secured F1
    TwoFloor k = twoFloor({60, 32}, true);
    TermNav& nav = kit::nav(k.ap, k.term);
    const NavIssue* is = issueOf(nav, NI_LEAK);
    CHECK_MSG(is != nullptr, issues(nav));
    if (is) {
        CHECK_MSG(has(is->text, "JOINS THE FREE ZONE OF F0 GROUND TO THE SECURED ZONE OF F1 DEPARTURES"), is->text);
        CHECK_MSG(has(is->text, "DO THIS: MOVE IT"), is->text);
    }
}

TEST(nav_lonely_escalator_end_is_reported_with_the_fix) {
    TwoFloor k = twoFloor({60, 10}, true);
    PolyArea& t = term(k.ap, k.term);
    // take the upper end away, as in a file saved before the ends came in pairs
    auto& up = t.floors[1].items;
    up.erase(std::remove_if(up.begin(), up.end(), [](const TermItem& i) { return i.type == ItemType::Escalator; }), up.end());
    TermNav& nav = kit::nav(k.ap, k.term);
    const NavIssue* o = issueOf(nav, NI_FLOORLINK);
    CHECK_MSG(o != nullptr, issues(nav));
    if (o) CHECK_MSG(has(o->text, "JOINS NO OTHER FLOOR") && has(o->text, "ADD OTHER END ON F1") && has(o->text, "LINKFLOORS"), o->text);
    const NavIssue* g = issueOf(nav, NI_GATE_IN);
    CHECK_MSG(g != nullptr, issues(nav));
    if (g) CHECK_MSG(has(g->text, "F1 DEPARTURES IS NOT JOINED TO F0 GROUND") && has(g->text, "LINKFLOORS"), g->text);
    const NavIssue* out = issueOf(nav, NI_GATE_OUT);
    CHECK(out != nullptr);
    CHECK_EQ((int)nav.orphans.size(), 1);
    // the fix the message asks for
    CHECK_EQ(addMissingFloorLinkEnds(k.ap, t), 1);
    TermNav& again = kit::nav(k.ap, k.term);
    CHECK_MSG(again.issues.empty(), issues(again));
}

TEST(nav_no_stairs_at_all_says_place_one) {
    TwoFloor k = twoFloor({60, 10}, true);
    PolyArea& t = term(k.ap, k.term);
    for (auto& f : t.floors)
        f.items.erase(std::remove_if(f.items.begin(), f.items.end(), [](const TermItem& i) { return i.type == ItemType::Escalator; }), f.items.end());
    TermNav& nav = kit::nav(k.ap, k.term);
    const NavIssue* g = issueOf(nav, NI_GATE_IN);
    CHECK_MSG(g != nullptr, issues(nav));
    if (g) CHECK_MSG(has(g->text, "NOTHING JOINS F0 GROUND AND F1 DEPARTURES") && has(g->text, "SECURED ZONE OF F0 GROUND"), g->text);
}

TEST(nav_international_zone_on_two_floors) {
    // F0: free hall, secured strip, its east part international behind a wall with a passport booth
    // each way. The escalator stands in the international part and comes out in the international
    // part of F1, where the gate is. Departing: security, passport, escalator. Arriving: escalator
    // down, passport out, belt, one-way exit.
    Airport ap;
    int t = area(ap, EntType::Terminal, box(0, 0, 140, 40));
    floors(ap, t, 2);
    zone(ap, t, 0, TZoneType::Secured, box(0, 0, 140, 20));
    zone(ap, t, 0, TZoneType::Intl, box(80, 0, 140, 20));
    wall(ap, t, 0, {{0, 20}, {140, 20}});
    wall(ap, t, 0, {{80, 0}, {80, 20}});
    item(ap, t, 0, ItemType::Entrance, {70, 40});
    item(ap, t, 0, ItemType::Security, {30, 20});
    item(ap, t, 0, ItemType::ExitDoor, {60, 20});
    item(ap, t, 0, ItemType::Baggage, {40, 9}, 90);
    item(ap, t, 0, ItemType::Passport, {80, 14}, 0);     // into the international zone
    item(ap, t, 0, ItemType::Passport, {80, 5}, 180);    // out of it
    zone(ap, t, 1, TZoneType::Secured, box(0, 0, 140, 40));
    zone(ap, t, 1, TZoneType::Intl, box(80, 0, 140, 40));
    wall(ap, t, 1, {{80, 0}, {80, 40}});
    int gate = item(ap, t, 1, ItemType::Gate, {120, 0});
    item(ap, t, 0, ItemType::Escalator, {110, 12}, 0);
    TermNav& nav = kit::nav(ap, t);
    CHECK_MSG(nav.issues.empty(), issues(nav));
    CHECK(gateIn(nav, gate));
    CHECK(gateOut(nav, gate));
    const NavGate* g = nav.gate(gate);
    CHECK(g && g->zone == PaxZone::Intl);
}

TEST(nav_international_without_passport_says_put_a_booth) {
    Airport ap;
    int t = area(ap, EntType::Terminal, box(0, 0, 140, 40));
    floors(ap, t, 1);
    zone(ap, t, 0, TZoneType::Secured, box(0, 0, 140, 20));
    zone(ap, t, 0, TZoneType::Intl, box(80, 0, 140, 20));
    wall(ap, t, 0, {{0, 20}, {140, 20}});
    wall(ap, t, 0, {{80, 0}, {80, 20}});
    item(ap, t, 0, ItemType::Entrance, {70, 40});
    item(ap, t, 0, ItemType::Security, {30, 20});
    item(ap, t, 0, ItemType::ExitDoor, {60, 20});
    item(ap, t, 0, ItemType::BusGate, {120, 0});
    TermNav& nav = kit::nav(ap, t);
    const NavIssue* in = issueOf(nav, NI_GATE_IN), *out = issueOf(nav, NI_GATE_OUT);
    CHECK_MSG(in && has(in->text, "INTO THE INTERNATIONAL ZONE") && has(in->text, "PASSPORT BOOTH OR AN E-GATE"), issues(nav));
    CHECK_MSG(out && has(out->text, "NOTHING LEADS OUT OF THE INTERNATIONAL ZONE") && has(out->text, "FRONT OUT OF"), issues(nav));
}

TEST(nav_why_no_route_for_one_passenger) {
    Simple k = simpleTerminal(false, true, true);
    TermNav& nav = kit::nav(k.ap, k.term);
    const NavGate* g = nav.gate(k.gate);
    int f = nav.field(g->floor, g->lounge);
    std::vector<float> pen(nav.portals.size(), 0);
    int first = -1;
    CHECK(nav.route(0, nav.doors[0].inside, f, pen, first) >= 1e8f);   // no way ...
    std::string w = nav.whyNoRoute(0, nav.doors[0].inside, f);            // ... and why
    CHECK_MSG(has(w, "NO SECURITY LANE") && has(w, "DO THIS"), w);
    // to a place that is reached the walking grid has no complaint about the design
    std::string ok = nav.whyNoRoute(0, nav.doors[0].inside, nav.field(0, {50, 35}));
    CHECK_MSG(!has(ok, "SECURITY LANE"), ok);
}

TEST(nav_regions_know_their_zones) {
    Simple k = simpleTerminal();
    TermNav& nav = kit::nav(k.ap, k.term);
    int free = nav.regionAt(0, {50, 35}), sec = nav.regionAt(0, {50, 5});
    CHECK(free >= 0 && sec >= 0 && free != sec);
    CHECK(nav.regZones[free] & 1);
    CHECK(nav.regZones[sec] & 2);
    CHECK_EQ(nav.regFloor[sec], 0);
    std::vector<char> set(nav.regionCount(), 0);
    set[free] = 1;
    nav.closure(set, false);
    CHECK(set[sec]);   // through security
    std::vector<char> back(nav.regionCount(), 0);
    back[free] = 1;
    nav.closure(back, true);
    CHECK(back[sec]);  // back out through the one-way exit
}

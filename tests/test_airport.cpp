// test_airport.cpp - the data model: saving and loading, the rules resolve() keeps, and what the
// editor does when an object is placed or a stand is linked (placeItem, linkStandToGate).
#include "economy.h"
#include "kit.h"
#include "test.h"
#include "tut2.h"
#include "sim.h"

using namespace kit;

TEST(airport_save_load_roundtrip) {
    Tut2 k = tutorial2();
    const std::string file = "build/roundtrip.apt";
    CHECK(k.ap.save(file));
    Airport b;
    CHECK(b.load(file));
    CHECK_EQ(b.runways.size(), k.ap.runways.size());
    CHECK_EQ(b.stands.size(), k.ap.stands.size());
    CHECK_EQ(b.paths.size(), k.ap.paths.size());
    CHECK_EQ(b.vparks.size(), k.ap.vparks.size());
    CHECK_EQ(b.roads.size(), k.ap.roads.size());
    CHECK_EQ(b.terminals.size(), (size_t)1);
    const PolyArea& t0 = k.ap.terminals[0];
    const PolyArea& t1 = b.terminals[0];
    CHECK_EQ(t1.floors.size(), t0.floors.size());
    for (size_t f = 0; f < t0.floors.size() && f < t1.floors.size(); f++) {
        CHECK(t1.floors[f].label == t0.floors[f].label);
        CHECK_EQ(t1.floors[f].items.size(), t0.floors[f].items.size());
        CHECK_EQ(t1.floors[f].walls.size(), t0.floors[f].walls.size());
        CHECK_EQ(t1.floors[f].zones.size(), t0.floors[f].zones.size());
        for (size_t i = 0; i < t0.floors[f].items.size() && i < t1.floors[f].items.size(); i++) {
            CHECK(dist(t0.floors[f].items[i].pos, t1.floors[f].items[i].pos) < 0.01f);
            CHECK(t0.floors[f].items[i].type == t1.floors[f].items[i].type);
        }
    }
    for (size_t i = 0; i < k.ap.stands.size(); i++) {
        CHECK(b.stands[i].boarding == k.ap.stands[i].boarding);
        CHECK_EQ(b.stands[i].gateId, k.ap.stands[i].gateId);
    }
    CHECK(b.nextId >= k.ap.nextId);
}

TEST(airport_runway_designators) {
    Airport ap;
    runway(ap, {-1000, 0}, {1000, 0});
    runway(ap, {0, -1000}, {0, 1000});
    CHECK(ap.runways[0].name == "09/27");
    CHECK(ap.runways[1].name == "36/18");
}

TEST(airport_jetway_gate_downstairs_becomes_ground_gate) {
    Airport ap;
    int t = area(ap, EntType::Terminal, box(0, 0, 60, 30));
    floors(ap, t, 1);
    TermItem it;
    it.id = ap.newId();
    it.type = ItemType::Gate;   // as old files had them
    it.pos = {20, 0};
    term(ap, t).floors[0].items.push_back(it);
    ap.resolve();
    CHECK(term(ap, t).floors[0].items[0].type == ItemType::BusGate);
}

TEST(place_refuses_what_the_rules_forbid) {
    Airport ap;
    int t = area(ap, EntType::Terminal, box(0, 0, 60, 30));
    floors(ap, t, 2);
    std::string why;
    CHECK(placeItem(ap, term(ap, t), 0, ItemType::Gate, {20, 0}, 0, &why) < 0);
    CHECK(has(why, "JETWAY GATE goes on floor 1 or 2"));
    CHECK(placeItem(ap, term(ap, t), 1, ItemType::BusGate, {20, 0}, 0, &why) < 0);
    CHECK(has(why, "GROUND GATE goes on the ground floor"));
    CHECK(placeItem(ap, term(ap, t), 0, ItemType::Door, {20, 15}, 0, &why) < 0);
    CHECK(has(why, "draw the WALL first"));
    CHECK(placeItem(ap, term(ap, t), 0, ItemType::Seats, {200, 15}, 0, &why) < 0);
    CHECK(has(why, "inside the terminal"));
    CHECK(placeItem(ap, term(ap, t), 0, ItemType::Entrance, {30, 200}, 0, &why) < 0);
    CHECK(has(why, "outer wall"));
}

TEST(place_gate_snaps_to_wall_and_gets_a_desk) {
    Airport ap;
    int t = area(ap, EntType::Terminal, box(0, 0, 60, 30));
    floors(ap, t, 2);
    std::vector<std::string> notes;
    int g = placeItem(ap, term(ap, t), 1, ItemType::Gate, {20, 3}, 0, nullptr, &notes);   // clicked 3 m inside
    CHECK(g >= 0);
    const TermItem* gi = findItem(ap, g);
    CHECK(gi && fabsf(gi->pos.y) < 0.01f);                  // in the wall
    CHECK(gi && fabsf(gi->rot - rad(-90)) < 0.01f);         // facing out (south)
    int desks = 0;
    for (auto& it : term(ap, t).floors[1].items) if (it.type == ItemType::GateDesk) desks++;
    CHECK_EQ(desks, 1);
    CHECK(notes.size() == 1 && has(notes[0], "Gate desk"));
}

TEST(place_gate_names_are_unique_over_all_floors) {
    Airport ap;
    int t = area(ap, EntType::Terminal, box(0, 0, 100, 30));
    floors(ap, t, 3);
    int a = placeItem(ap, term(ap, t), 1, ItemType::Gate, {20, 0}, 0);
    int b = placeItem(ap, term(ap, t), 2, ItemType::Gate, {60, 0}, 0);
    int c = placeItem(ap, term(ap, t), 0, ItemType::BusGate, {80, 0}, 0);
    CHECK(findItem(ap, a)->name == "G1");
    CHECK(findItem(ap, b)->name == "G2");
    CHECK(findItem(ap, c)->name == "GG1");
}

TEST(place_security_faces_the_secured_side) {
    Simple k = simpleTerminal();   // secured zone south of the wall at y = 20
    const TermItem* s = findItem(k.ap, k.security);
    CHECK(s && fabsf(s->pos.y - 20) < 0.01f);
    CHECK(s && sinf(s->rot) < -0.99f);   // front south, into the secured zone
    const TermItem* e = findItem(k.ap, k.exitDoor);
    CHECK(e && sinf(e->rot) > 0.99f);    // the one-way exit points out, north
}

TEST(link_jetway_needs_a_near_stand) {
    Airport ap;
    area(ap, EntType::Apron, box(-100, -200, 200, 0));
    int t = area(ap, EntType::Terminal, box(0, 0, 100, 30));
    floors(ap, t, 2);
    int near = stand(ap, {30, -30}, 90);     // front 7.5 m from the wall
    int far = stand(ap, {120, -120}, 90);
    int g = item(ap, t, 1, ItemType::Gate, {17, 0});
    bool changed = true;
    std::string msg = linkStandToGate(ap, term(ap, t), 1, g, far, &changed);
    CHECK(!changed);
    CHECK(has(msg, "a jetway reaches at most"));
    CHECK(link(ap, t, 1, g, near));
    CHECK(ap.findStand(near)->boarding == Boarding::Jetway);
    // linked again = unlinked
    linkStandToGate(ap, term(ap, t), 1, g, near, &changed);
    CHECK(changed && ap.findStand(near)->boarding != Boarding::Jetway);
}

TEST(jetway_docks_on_the_side_of_its_gate) {
    for (float gx : {17.0f, 43.0f}) {   // the gate left, then right of the stand's centre line
        Airport ap;
        area(ap, EntType::Apron, box(-100, -200, 200, 0));
        int t = area(ap, EntType::Terminal, box(0, 0, 100, 30));
        floors(ap, t, 2);
        int st = stand(ap, {30, -30}, 90);
        int g = item(ap, t, 1, ItemType::Gate, {gx, 0});
        CHECK(link(ap, t, 1, g, st));
        const Stand& s = *ap.findStand(st);
        JetGeom jg = jetGeom(ap, s, nullptr);
        CHECK(jg.ok);
        // the door and the cab are on the gate's side of the centre line: no diagonal across the nose
        float gateSide = dot(Vec2{gx, 0} - s.pos, s.side()), doorSide = dot(jg.door - s.pos, s.side());
        CHECK_MSG(gateSide * doorSide > 0, TextFormat("gate x %.0f: gate side %.1f, door side %.1f", gx, gateSide, doorSide));
        CHECK(gateSide * dot(jg.cab - s.pos, s.side()) > 0);
    }
}

TEST(stands_overlap_only_when_they_share_ground) {
    Stand a, b;
    a.pos = {0, 0}; a.width = 42; a.length = 48; a.rot = kPi / 2;
    b = a;
    b.pos = {42, 0};          // side by side, edges touching: a row
    CHECK(!standsOverlap(a, b));
    b.pos = {40, 0};          // 2 m into each other
    CHECK(standsOverlap(a, b));
    b.pos = {0, 50};
    b.rot = kPi / 4;          // turned 45 deg, its corner reaching into a
    CHECK(standsOverlap(a, b));
    b.pos = {0, 70};
    CHECK(!standsOverlap(a, b));
}

// A ground gate belongs to no stand: nothing is linked, every stand without a bridge uses any of them.
TEST(ground_gates_belong_to_no_stand) {
    Airport ap;
    area(ap, EntType::Apron, box(-100, -300, 300, 0));
    int t = area(ap, EntType::Terminal, box(0, 0, 100, 30));
    floors(ap, t, 1);
    int far = stand(ap, {200, -200}, 90);
    int near = stand(ap, {60, -30}, 90);
    int g = item(ap, t, 0, ItemType::BusGate, {20, 0});
    CHECK(ap.findStand(far)->boarding == Boarding::Bus);
    CHECK(ap.findStand(near)->boarding != Boarding::Bus);
    CHECK_EQ(ap.standsOfGate(g), 2);
    bool changed = true;
    std::string msg = linkStandToGate(ap, term(ap, t), 0, g, far, &changed);
    CHECK_MSG(!changed && has(msg, "belongs to no stand"), msg);
    // an older file that had it linked: the link is dropped, the gate still serves the stand
    ap.findStand(far)->gateId = g;
    ap.resolve();
    CHECK_EQ(ap.findStand(far)->gateId, -1);
    CHECK_EQ((int)ap.groundGates(*ap.findStand(far)).size(), 1);
}

TEST(remote_stand_takes_both_kinds_of_flight_with_a_ground_gate_in_each_zone) {
    Airport ap;
    area(ap, EntType::Apron, box(-100, -300, 300, 0));
    int t = area(ap, EntType::Terminal, box(0, 0, 100, 30));
    floors(ap, t, 1);
    zone(ap, t, 0, TZoneType::Secured, box(0, 0, 100, 15));
    zone(ap, t, 0, TZoneType::Intl, box(50, 0, 100, 15));
    int far = stand(ap, {200, -200}, 90);
    int gDom = item(ap, t, 0, ItemType::BusGate, {20, 0});
    CHECK_EQ(ap.standServes(*ap.findStand(far)), 1);
    int gInt = item(ap, t, 0, ItemType::BusGate, {80, 0});
    const Stand& s = *ap.findStand(far);
    CHECK_EQ(ap.standServes(s), 3);      // domestic and international flights
    const TermItem* d = ap.gateOfStand(s, nullptr, nullptr, false, 0);
    const TermItem* i = ap.gateOfStand(s, nullptr, nullptr, false, 1);
    CHECK(d && d->id == gDom);
    CHECK(i && i->id == gInt);
}

// Desks make a ground gate small or big: the kit sets one, two or three.
TEST(ground_gate_desks_as_asked) {
    Airport ap;
    area(ap, EntType::Apron, box(-100, -300, 300, 0));
    int t = area(ap, EntType::Terminal, box(0, 0, 100, 60));
    floors(ap, t, 1);
    zone(ap, t, 0, TZoneType::Secured, box(0, 0, 100, 40));
    int g = item(ap, t, 0, ItemType::BusGate, {50, 0});
    for (int want : {2, 3, 1}) {
        int d = 0;
        gateKit(ap, term(ap, t), 0, g, &d, want);
        CHECK_EQ(d, want);
        int agents = 0;
        for (auto& v : nav(ap, t).services) if (v.kind == SV_GATEDESK && v.gate == g) agents++;
        CHECK_EQ(agents, 2 * want);
    }
}

// A double bridge: only on big stands with a bridge, saved with the design, and it costs.
TEST(double_bridge_on_big_stands_only) {
    Airport ap;
    area(ap, EntType::Apron, box(-100, -300, 300, 0));
    int t = area(ap, EntType::Terminal, box(0, 0, 200, 40));
    floors(ap, t, 2);
    int big = stand(ap, {50, -50}, 90, 'E'), small = stand(ap, {150, -32}, 90);
    int g1 = item(ap, t, 1, ItemType::Gate, {38, 0}), g2 = item(ap, t, 1, ItemType::Gate, {138, 0});
    CHECK(link(ap, t, 1, g1, big));
    CHECK(link(ap, t, 1, g2, small));
    double was = bridgePrice(*ap.findStand(big));
    ap.findStand(big)->bridges = ap.findStand(small)->bridges = 2;
    ap.resolve();
    CHECK_EQ(ap.findStand(big)->bridges, 2);
    CHECK_EQ(ap.findStand(small)->bridges, 1);   // code C: one is enough
    CHECK(bridgePrice(*ap.findStand(big)) > was * 1.5);
    CHECK(ap.save("build/double.apt"));
    Airport b;
    CHECK(b.load("build/double.apt"));
    CHECK_EQ(b.findStand(big)->bridges, 2);
    link(ap, t, 1, g1, big);   // the bridge goes: so does its second tunnel
    CHECK_EQ(ap.findStand(big)->bridges, 1);
}

TEST(taxi_paths_split_where_joined) {
    Airport ap;
    runway(ap, {-500, 0}, {500, 0});
    path(ap, {{-200, 100}, {200, 100}});
    size_t before = ap.paths.size();
    path(ap, {{0, 0}, {0, 100}});   // joins the middle of the first one: that one is split there
    CHECK_EQ(ap.paths.size(), before + 2);
    int attached = 0;
    for (auto& p : ap.paths) if (ap.endAttached(p, false) || ap.endAttached(p, true)) attached++;
    CHECK(attached >= 2);
}

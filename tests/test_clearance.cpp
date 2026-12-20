// test_clearance.cpp - the room the wings need beside a taxi path (the design hints), and the runway
// relation shared by the tower and the hints.
#include "cad.h"
#include "kit.h"
#include "test.h"
#include <cmath>
#include <cstdio>

using namespace kit;

TEST(wing_room_table) {
    // ICAO's centre line to object distances (half the code's largest wingspan plus a margin),
    // rounded up to 5 m - and never less than ICAO's own figure
    const float icaoApron[6] = {12, 16.5f, 22.5f, 33.5f, 40, 47.5f}, icaoOff[6] = {15.5f, 20, 26, 37, 43.5f, 51};
    for (int i = 0; i < 6; i++) {
        char c = (char)('A' + i);
        float a = wingClearNeed(c, true), o = wingClearNeed(c, false);
        CHECK(a >= icaoApron[i] && a < icaoApron[i] + 5 && fmodf(a, 5) == 0);
        CHECK((o >= icaoOff[i] || c == 'F') && o < icaoOff[i] + 5 && fmodf(o, 5) == 0);   // (F: just below)
        CHECK(o >= a);
    }
    CHECK_EQ(wingClearNeed('C', true), 25.0f);
    CHECK_EQ(wingClearNeed('E', false), 45.0f);
    // code F: the dashed lines beside a taxi path are 100 m apart, on an apron and off it
    CHECK_EQ(2 * wingClearNeed('F', true), 100.0f);
    CHECK_EQ(2 * wingClearNeed('F', false), 100.0f);
    CHECK_EQ(wingCodeFor(30, true), 'C');
    CHECK_EQ(wingCodeFor(40, true), 'E');
    CHECK_EQ(wingCodeFor(40, false), 'D');
    CHECK_EQ(wingCodeFor(10, false), 0);
    // the paved width is for the wheels
    CHECK_EQ(codeForTaxiWidth(23), 'F');   // E and F need the same: a path made for a 777 takes an A380
    CHECK_EQ(taxiWidthNeed('F'), taxiWidthNeed('E'));
    CHECK_EQ(codeForTaxiWidth(22), 'D');
    CHECK_EQ(codeForTaxiWidth(18), 'D');
    CHECK_EQ(codeForTaxiWidth(15), 'C');
    CHECK_EQ(codeForTaxiWidth(5), 0);
}

TEST(wing_room_finds_the_nearest_object) {
    Airport ap;
    int t = area(ap, EntType::Terminal, box(0, 0, 100, 40));
    (void)t;
    // a path along the terminal, 30 m from its south wall, off the aprons
    WingClear k = wingClearance(ap, {{-50, -30}, {150, -30}});
    CHECK(fabsf(k.d - 30) < 0.1f);
    CHECK_MSG(k.what.find("TERMINAL") == 0, k.what);
    CHECK_EQ(k.code, 'C');   // 30 m <= 30 < 40 m: code C off the aprons
    CHECK(!k.apron);
    // the same on an apron: code D needs 35 m - not yet; 30 m is still code C
    area(ap, EntType::Apron, box(-60, -80, 160, -1));
    k = wingClearance(ap, {{-50, -30}, {150, -30}});
    CHECK(k.apron);
    CHECK_EQ(k.code, 'C');
    // 45 m away on the apron: E (40) clears, F (50) does not
    k = wingClearance(ap, {{-50, -45}, {150, -45}});
    CHECK_EQ(k.code, 'E');
    // a path through the building
    k = wingClearance(ap, {{50, -30}, {50, 20}});
    CHECK(k.d < 0.01f && k.code == 0);
    // nothing near: every code
    k = wingClearance(ap, {{-500, -900}, {500, -900}});
    CHECK(k.d > 1e8f && k.code == 'F');
}

TEST(wing_room_skips_the_stand_a_path_leads_into) {
    Airport ap;
    area(ap, EntType::Apron, box(-200, -100, 200, 100));
    int s1 = stand(ap, {0, 0}, 90, 'C');     // nose north
    int s2 = stand(ap, {48, 0}, 90, 'C');    // its neighbour
    // the lead-in to s1's tail: the neighbour beside it does not count on that stretch
    const Stand* a = ap.findStand(s1);
    Vec2 entry = a->pos - a->nose() * (a->length * 0.5f);
    WingClear k = wingClearance(ap, {{0, -80}, entry}, -1, s1);
    CHECK_MSG(k.d > 1e8f, k.what);
    // a path passing behind the row, 10 m from the tails: the parked aircraft are in the way
    float y = entry.y - 10;
    k = wingClearance(ap, {{-100, y}, {100, y}});
    CHECK(fabsf(k.d - 10) < 0.5f);
    CHECK_MSG(k.what.find("STAND") == 0, k.what);
    CHECK_EQ(k.code, 0);
    (void)s2;
}

TEST(runway_relation_shared_rule) {
    Runway a, b;
    a.a = {-1200, 0}; a.b = {1200, 0}; a.width = 45;
    b.a = {-1200, 500}; b.b = {1200, 500}; b.width = 45;
    float sp = 0;
    CHECK_EQ(runwayRelationOf(a, b, &sp), 2);
    CHECK(fabsf(sp - 500) < 0.5f);
    b.a.y = b.b.y = 900;
    CHECK_EQ(runwayRelationOf(a, b), 3);
    b.a.y = b.b.y = 1200;
    CHECK_EQ(runwayRelationOf(a, b), 4);
    b.a = {0, -800}; b.b = {600, 800};
    CHECK_EQ(runwayRelationOf(a, b), 1);
}

// Not a rule of the game (the wing room is a hint): how the built-in airports fare, for the record.
TEST(wing_room_of_the_built_in_airports) {
    for (int which = 0; which < 2; which++) {
        Airport ap = which ? tutorial2().ap : Airport::demo();
        int bad = 0;
        for (auto& p : ap.paths) {
            int s0 = p.start.type == AnchorType::StandEntry ? p.start.ref : -1, s1 = p.end.type == AnchorType::StandEntry ? p.end.ref : -1;
            WingClear k = wingClearance(ap, p.pts, s0, s1);
            char wheels = codeForTaxiWidth(p.width);
            if (k.code < wheels) {
                bad++;
                printf("    %s %s: wheels %c, wings %c - %s %.1f m%s\n", which ? "TUTORIAL 2" : "DEMO", p.name.c_str(), wheels ? wheels : '-', k.code ? k.code : '-',
                       k.what.c_str(), k.d, k.apron ? " (apron)" : "");
            }
        }
        printf("    %s: %d of %zu taxi paths narrower for the wings than for the wheels\n", which ? "TUTORIAL 2" : "DEMO", bad, ap.paths.size());
    }
    CHECK(true);
}

// The wings a path is planned for: the stands whose aircraft taxi on it, not the biggest stand of
// the airport (the user's pier: a 25 m lead-in to an E stand is drawn for E, though A380 stands
// are elsewhere on the field).
TEST(wing_room_is_planned_for_the_stands_a_path_serves) {
    Airport ap;
    CHECK(ap.load("tests/data/user_pier.apt"));
    CHECK(ap.findPath(154) && ap.findStand(114) && ap.findStand(114)->code == 'E');
    char big = 0;
    CHECK_EQ(pathWingCode(ap, 25, &big, 154), 'E');   // TP2: wheels for F, but it leads to B10 alone
    CHECK_EQ(big, 'E');
    CHECK_EQ(pathTrafficCode(ap, 273), 'F');          // TP117: the way into A21, an A380 stand
    CHECK_EQ(pathWingCode(ap, 25, nullptr, 273), 'F');
    CHECK_EQ(pathWingCode(ap, 18, nullptr, 273), 'D');   // never more than the width takes
    CHECK_EQ(pathWingCode(ap, 25, nullptr, -1, 114), 'E');   // a path being drawn to B10
    // a path most stands of the field are reached over is planned for the biggest of them
    char most = 0;
    int pid = -1;
    for (auto& p : ap.paths) {
        char c = pathTrafficCode(ap, p.id);
        if (c > most) { most = c; pid = p.id; }
    }
    CHECK_EQ(most, 'F');
    CHECK(pid >= 0);
}

TEST(taxi_path_width_of_code_e_takes_an_a380) {
    // the same path width for E and F (23 m): an airport with F stands, every taxi path made for a 777
    Airport ap;
    CHECK(ap.load("tests/data/user_pier.apt"));
    const AircraftInfo* a380 = aircraftById("A388");
    CHECK(a380 && a380->code == 'F');
    auto problem = [&](float width) {
        for (auto& p : ap.paths) p.width = width;
        ap.resolve();
        Sim sim;
        sim.attach(&ap, "");
        return sim.typeProblem(a380, 800);
    };
    std::string at23 = problem(taxiWidthNeed('E')), at22 = problem(22);
    CHECK_MSG(at23.empty(), "23 m: " + at23);
    CHECK_MSG(!at22.empty(), "22 m is too narrow");
    printf("\n        22 m: %s", at22.c_str());
}

TEST(taxi_path_width_set_by_code) {
    // the player picks a size code, not metres: CODE D with the taxi path tool in hand makes the next
    // path 18 m wide; with a path selected it widens that path, and the wheels of that code fit it
    Airport ap = Airport::demo();
    CHECK(!ap.paths.empty());
    if (ap.paths.empty()) return;
    CadEditor cad;
    cad.open(&ap);
    cad.debugTool(3, {}, {0, 0});   // Tool::TaxiPath
    cad.debugCommand("CODE B");
    CHECK(fabsf(cad.debugPathWidth() - 10.5f) < 0.01f);
    CHECK_EQ(codeForTaxiWidth(cad.debugPathWidth()), 'B');
    cad.debugTool(0, {}, {0, 0});   // Tool::Select
    cad.debugSelect(EntType::TaxiPath, 0);
    std::string said = cad.debugCommand("CODE e");
    CHECK_MSG(fabsf(ap.paths[0].width - 23) < 0.01f, said);
    for (char c = 'A'; c <= 'F'; c++) CHECK_EQ(codeForTaxiWidth(taxiWidthNeed(c)), c == 'E' ? 'F' : c);   // the two tables agree
}

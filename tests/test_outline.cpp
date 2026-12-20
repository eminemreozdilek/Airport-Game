// test_outline.cpp - upper floors that reach out over the apron (outline.cpp), what may lie under
// them, and the taxiway that is laid under a taxi path drawn over grass.
#include "cad.h"
#include "kit.h"
#include "sim.h"
#include "termnav.h"
#include "test.h"
#include <cmath>
#include <cstdio>

using namespace kit;

namespace {
float areaOf(const std::vector<Vec2>& p) { return fabsf(polyArea(p)); }

// The simple terminal (100 x 40 m, secured strip in the south) with an apron round its south side and a
// second floor joined by an escalator in the secured zone.
struct Over { Simple k; int apron = -1; };
Over twoFloors() {
    Over o;
    o.k = simpleTerminal();
    Airport& ap = o.k.ap;
    o.apron = area(ap, EntType::Apron, box(-60, -160, 160, -0.5f));
    floors(ap, o.k.term, 2);
    term(ap, o.k.term).floors[0].height = 6;
    zone(ap, o.k.term, 1, TZoneType::Secured, box(0, 0, 100, 20));
    wall(ap, o.k.term, 1, {{0, 20}, {100, 20}});
    item(ap, o.k.term, 0, ItemType::Escalator, {70, 10}, 0);
    ap.resolve();
    return o;
}
}  // namespace

TEST(outline_join_and_cut) {
    std::vector<Vec2> out, a = box(0, 0, 100, 40);
    CHECK(polyCombine(a, box(20, -15, 60, 5), true, out));      // reaches out at the bottom, overlapping
    CHECK(fabsf(areaOf(out) - (4000 + 40 * 15)) < 1);
    CHECK_EQ((int)out.size(), 8);
    CHECK(polyCombine(a, box(20, -15, 60, 0), true, out));      // drawn exactly against the wall
    CHECK(fabsf(areaOf(out) - 4600) < 1);
    CHECK(polyCombine(a, box(0, -15, 100, 0), true, out));      // the whole wall: a bigger rectangle, no spare corners
    CHECK(fabsf(areaOf(out) - 5500) < 1);
    CHECK_EQ((int)out.size(), 4);
    CHECK(polyCombine(a, box(-10, -10, 110, 50), true, out));   // all round
    CHECK(fabsf(areaOf(out) - 7200) < 1);
    CHECK(!polyCombine(a, box(10, 10, 20, 20), true, out));     // inside: nothing new
    CHECK(!polyCombine(a, box(200, 0, 260, 40), true, out));    // somewhere else
    CHECK(!polyCombine(a, box(200, 0, 600, 400), true, out));   // ... also when it is the bigger one
    CHECK(polyCombine(a, box(80, 20, 120, 60), false, out));    // a corner cut off
    CHECK(fabsf(areaOf(out) - 3600) < 1);
    CHECK_EQ((int)out.size(), 6);
    CHECK(!polyCombine(a, box(200, 0, 260, 40), false, out));
    // turned by 30 degrees, like terminals usually are
    auto turn = [](std::vector<Vec2> p) { for (auto& q : p) q = {q.x * 0.8660254f - q.y * 0.5f, q.x * 0.5f + q.y * 0.8660254f}; return p; };
    CHECK(polyCombine(turn(a), turn(box(20, -15, 60, 0)), true, out));
    CHECK_MSG(fabsf(areaOf(out) - 4600) < 2, TextFormat("%.1f m2", areaOf(out)));
}

TEST(outline_over_the_apron_but_not_over_a_stand_or_path) {
    Over o = twoFloors();
    Airport& ap = o.k.ap;
    PolyArea& t = term(ap, o.k.term);
    int st = stand(ap, {50, -60}, 90);   // nose towards the terminal, its front edge at y = -32.5
    std::vector<Vec2> out;
    CHECK(polyCombine(t.pts, box(0, -20, 100, 0), true, out));
    CHECK_MSG(setFloorOutline(ap, t, 1, out).empty(), "20 m out over the apron: that is the idea");
    CHECK(hasOverhang(t, 1) && !hasOverhang(t, 0));
    CHECK(overhangProblems(ap).empty());
    CHECK(fabsf(floorArea(t, 1) - 6000) < 1 && fabsf(floorArea(t, 0) - 4000) < 1);
    CHECK(polyCombine(t.pts, box(0, -45, 100, 0), true, out));
    CHECK(has(setFloorOutline(ap, t, 1, out), "STAND"));        // over the parking area: refused, nothing changed
    CHECK(fabsf(floorArea(t, 1) - 6000) < 1);
    CHECK(!setFloorOutline(ap, t, 0, out).empty());             // the ground floor is the terminal's outline
    CHECK(!setFloorOutline(ap, t, 1, box(300, 0, 400, 40)).empty());   // nothing holds it up
    // the other way round: what is put under it
    CHECK(!underUpperFloor(ap, box(10, -15, 30, -5)).empty());
    CHECK(underUpperFloor(ap, box(10, -60, 30, -25)).empty());
    CHECK(!underUpperFloor(ap, {{-50, -10}, {150, -10}}, 23).empty());
    CHECK(underUpperFloor(ap, {{-50, -90}, {150, -90}}, 23).empty());
    ap.findStand(st)->pos = {50, -30};
    CHECK_EQ((int)overhangProblems(ap).size(), 1);
    // a ground floor too low for a bus
    ap.findStand(st)->pos = {50, -60};
    t.floors[0].height = 3.5f;
    CHECK(overhangProblems(ap).size() == 1 && has(overhangProblems(ap)[0], "BUS"));
}

TEST(outline_gates_move_with_their_wall_and_it_is_saved) {
    Over o = twoFloors();
    Airport& ap = o.k.ap;
    PolyArea& t = term(ap, o.k.term);
    int gate = item(ap, o.k.term, 1, ItemType::Gate, {30, 1});
    CHECK(fabsf(findItem(ap, gate)->pos.y) < 0.1f);
    std::vector<Vec2> out;
    CHECK(polyCombine(t.pts, box(0, -20, 100, 0), true, out));
    CHECK(setFloorOutline(ap, t, 1, out).empty());
    ap.resolve();
    const TermItem* g = findItem(ap, gate);
    CHECK_MSG(fabsf(g->pos.y + 20) < 0.1f && fabsf(g->pos.x - 30) < 0.1f, TextFormat("the gate is at %.1f, %.1f", g->pos.x, g->pos.y));
    zone(ap, o.k.term, 1, TZoneType::Secured, box(0, -20, 100, 0));
    CHECK_MSG(itemProblem(t, t.floors[1], *g).empty(), itemProblem(t, t.floors[1], *g));
    CHECK_MSG(navFor(t).issues.empty(), issues(navFor(t)));   // people walk out over the apron to the gate
    unsigned h = termHash(t);
    CHECK(ap.save("build/outline.apt"));
    Airport b;
    CHECK(b.load("build/outline.apt"));
    CHECK(fabsf(floorArea(b.terminals[0], 1) - 6000) < 1);
    CHECK(b.terminals[0].floors[0].outline.empty());
    CHECK(navFor(b.terminals[0]).issues.empty());
    (void)h;
    // and back to the ground floor's outline: the gate comes back too
    CHECK(setFloorOutline(ap, t, 1, {}).empty());
    CHECK(fabsf(findItem(ap, gate)->pos.y) < 0.1f);
}

TEST(outline_a_jetway_starts_at_the_upper_floor) {
    // the stand is 24 m from the ground floor, 4 m from the floor above
    Over o = twoFloors();
    Airport& ap = o.k.ap;
    PolyArea& t = term(ap, o.k.term);
    int st = stand(ap, {30, -24 - 27.5f}, 90);
    int gate = item(ap, o.k.term, 1, ItemType::Gate, {30, 1});
    bool linked = true;
    CHECK(has(linkStandToGate(ap, t, 1, gate, st, &linked), "24.0 m") && !linked);
    std::vector<Vec2> out;
    CHECK(polyCombine(t.pts, box(0, -20, 100, 0), true, out));
    CHECK(setFloorOutline(ap, t, 1, out).empty());
    zone(ap, o.k.term, 1, TZoneType::Secured, box(0, -20, 100, 0));
    CHECK(link(ap, o.k.term, 1, gate, st));
    ap.resolve();
    CHECK(ap.findStand(st)->boarding == Boarding::Jetway);
    ap.terminals[0].floors[1].outline.clear();   // without it the bridge would hang in the air
    ap.resolve();
    CHECK(ap.findStand(st)->boarding != Boarding::Jetway);
}

TEST(outline_vehicles_drive_under_it) {
    Over o = twoFloors();
    Airport& ap = o.k.ap;
    PolyArea& t = term(ap, o.k.term);
    std::vector<Vec2> out;
    CHECK(polyCombine(t.pts, box(0, -25, 100, 0), true, out));
    CHECK(setFloorOutline(ap, t, 1, out).empty());
    std::vector<Vec2> cols = overhangColumns(ap, t);
    CHECK(cols.size() >= 6);
    for (Vec2 c : cols) CHECK(pointInPoly(c, t.floors[1].outline) && !pointInPoly(c, t.pts));
    DriveGrid g;
    g.build(ap);
    // straight along the building, under the floor
    int under = 0, blocked = 0;
    for (float x = 2; x < 98; x += 3) (g.open(g.cellAt({x, -12}), -1, -1) ? under : blocked)++;
    CHECK_MSG(under > 28, TextFormat("%d cells open, %d blocked", under, blocked));
    for (Vec2 c : cols) CHECK(!g.open(g.cellAt(c), -1, -1));   // not through a column
    CHECK(!g.open(g.cellAt({50, 10}), -1, -1));                // nor through the ground floor
}

TEST(outline_the_editor_keeps_stands_and_paths_out) {
    Over o = twoFloors();
    Airport& ap = o.k.ap;
    CadEditor cad;
    cad.open(&ap);
    cad.debugTerminal(1, {50, 20}, 4);
    cad.debugCommand("ADDAREA");
    cad.debugCommand("0,0");
    cad.debugCommand("100,0");
    std::string said = cad.debugCommand("100,-20");
    CHECK_MSG(hasOverhang(ap.terminals[0], 1), said);
    CHECK(fabsf(floorArea(ap.terminals[0], 1) - 6000) < 1);
    cad.debugCommand("UNDO");
    CHECK(!hasOverhang(ap.terminals[0], 1));
    cad.debugCommand("REDO");
    CHECK(hasOverhang(ap.terminals[0], 1));
    cad.debugCommand("BACK");
    size_t n = ap.stands.size(), p = ap.paths.size(), v = ap.vparks.size();
    cad.debugCommand("STAND");
    cad.debugCommand("50,-30");
    cad.debugCommand("90");
    CHECK_EQ(ap.stands.size(), n);
    cad.debugCommand("TAXIPATH");
    cad.debugCommand("-40,-10");
    cad.debugCommand("140,-10");
    cad.debugTool(3, {{-40, -10}, {140, -10}}, {0, 0});
    cad.debugFinish();
    CHECK_EQ(ap.paths.size(), p);
    cad.debugTool(9, {{10, -18}, {40, -18}}, {0, 0});   // a vehicle park
    cad.debugCommand("40,-4");
    CHECK_EQ(ap.vparks.size(), v);
    // beside it they all go
    cad.debugTool(9, {{10, -60}, {40, -60}}, {0, 0});
    cad.debugCommand("40,-30");
    CHECK_EQ(ap.vparks.size(), v + 1);
    cad.debugTool(3, {{-40, -90}, {140, -90}}, {0, 0});
    cad.debugFinish();
    CHECK_EQ(ap.paths.size(), p + 1);
}

TEST(taxiway_comes_with_a_path_over_grass) {
    Airport ap;
    runway(ap, {-600, 0}, {600, 0});
    area(ap, EntType::Apron, box(-100, 200, 100, 400));
    CadEditor cad;
    cad.open(&ap);
    cad.debugTool(3, {{0, 0}, {0, 120}, {60, 180}, {60, 300}}, {0, 0});   // runway, grass, a bend, apron
    cad.debugFinish();
    CHECK_EQ((int)ap.paths.size(), 1);
    CHECK_EQ((int)ap.taxiways.size(), 1);
    if (ap.taxiways.empty()) return;
    const PolyArea& w = ap.taxiways[0];
    // pavement under the wheels all the way, nothing on the apron or the runway but the overlap
    CHECK(!pathOnGrass(ap, ap.paths[0].pts, ap.paths[0].width));
    for (float s : {30.0f, 60.0f, 110.0f}) CHECK(pointInPoly({0, s}, w.pts) && pointInPoly({11, s}, w.pts) && !pointInPoly({16, s}, w.pts));
    CHECK(pointInPoly({30, 150}, w.pts));
    CHECK(!pointInPoly({60, 260}, w.pts) && !pointInPoly({0, 5}, w.pts));
    float len = 0;
    for (size_t i = 0; i + 1 < ap.paths[0].pts.size(); i++) len += dist(ap.paths[0].pts[i], ap.paths[0].pts[i + 1]);
    CHECK_MSG(areaOf(w.pts) < (len - 100) * (ap.paths[0].width + 4), TextFormat("%.0f m2", areaOf(w.pts)));
    // on the apron: none
    cad.debugTool(3, {{60, 300}, {-60, 300}}, {0, 0});
    cad.debugFinish();
    CHECK_EQ((int)ap.taxiways.size(), 1);
    // a path from an older file: PAVE does it, once
    path(ap, {{300, 0}, {300, 300}}, 23);
    CHECK(pathOnGrass(ap, ap.paths.back().pts, 23));
    cad.debugTool(0, {}, {0, 0});
    cad.debugCommand("PAVE");
    CHECK_EQ((int)ap.taxiways.size(), 2);
    cad.debugCommand("PAVE");
    CHECK_EQ((int)ap.taxiways.size(), 2);
    cad.debugCommand("UNDO");
    CHECK_EQ((int)ap.taxiways.size(), 1);
}

TEST(outline_boarding_over_the_apron) {
    // TUTORIAL 2 with its first floor reaching out 12 m over the apron behind the jetway stands' noses:
    // the airport runs a morning, people board from there and nobody gets lost
    Tut2 k = tutorial2();
    Airport& ap = k.ap;
    PolyArea& t = term(ap, k.term);
    Vec2 mn = t.pts[0], mx = mn;
    for (auto& p : t.pts) { mn.x = std::min(mn.x, p.x); mn.y = std::min(mn.y, p.y); mx.x = std::max(mx.x, p.x); mx.y = std::max(mx.y, p.y); }
    // out over the landside, where nothing parks
    std::vector<Vec2> out;
    CHECK(polyCombine(floorPts(t, 1), box(mn.x, mx.y, mx.x, mx.y + 14), true, out));
    std::string why = setFloorOutline(ap, t, 1, out);
    CHECK_MSG(why.empty(), why);
    ap.resolve();
    CHECK_MSG(navFor(t).issues.empty(), issues(navFor(t)));
    Sim sim;
    sim.attach(&ap, "");
    sim.setOpen(true, true);
    sim.speedIdx = 4;
    int outside = 0, lost = 0;
    for (int i = 0; i < 3 * 600; i++) {
        sim.update(0.1f);
        if (i % 10) continue;
        PaxAudit a = sim.paxAudit();
        outside = std::max(outside, a.outside);
        lost = std::max(lost, a.lost);
    }
    CHECK_EQ(outside, 0);
    CHECK_EQ(lost, 0);
    CHECK_EQ(sim.trapped, 0);
    CHECK(sim.handled > 0);
}

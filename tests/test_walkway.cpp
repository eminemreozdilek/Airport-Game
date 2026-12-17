// test_walkway.cpp - moving walkways: a belt each way (or one), any length. People step on at one
// end and walk on it half again as fast; the way finder takes it when that is quicker.
#include "kit.h"
#include "sim.h"
#include "termnav.h"
#include "test.h"
#include <fstream>

TEST(walkway_is_taken_and_saves_time) {
    // the player's pier: a corridor about 50 m wide between the gate rows (y 1050 - 1098), floor 1.
    // A 150 m moving walkway down its middle.
    Airport ap;
    CHECK(ap.load("tests/data/user_pier.apt"));
    PolyArea& t = ap.terminals[0];
    const int fi = 1;
    Vec2 from{-1140, 1074}, to{-960, 1074};
    std::vector<float> pen;
    int first = -1;
    TermNav& nav0 = navFor(t);
    pen.assign(nav0.portals.size(), 0);
    float before = nav0.route(fi, from, nav0.field(fi, to), pen, first);
    std::string why;
    int id = placeItem(ap, t, fi, ItemType::MovingWalk, {-1050, 1074}, 0, &why);
    CHECK_MSG(id >= 0, why);
    for (auto& it : t.floors[fi].items) if (it.id == id) { CHECK_EQ(it.staff, 2); it.len = 150; }
    // saved and loaded with its length
    ap.save("build/walkway.apt");
    Airport back;
    CHECK(back.load("build/walkway.apt"));
    float len = 0;
    for (auto& it : back.terminals[0].floors[fi].items) if (it.id == id) len = it.len;
    CHECK_MSG(fabsf(len - 150) < 0.01f, TextFormat("loaded length %.1f", len));

    TermNav& nav = navFor(t);
    int belts = 0;
    for (auto& L : nav.links) if (L.kind == 3 && L.item == id) belts++;
    CHECK_EQ(belts, 2);
    pen.assign(nav.portals.size(), 0);
    first = -1;
    float after = nav.route(fi, from, nav.field(fi, to), pen, first);
    bool onBelt = first >= 0 && nav.portals[first].link >= 0 && nav.links[nav.portals[first].link].kind == 3;
    CHECK_MSG(onBelt, "the way from one end of the pier to the other goes over the walkway");
    CHECK_MSG(after < before * 0.8f, TextFormat("cost %.0f without the walkway, %.0f with it", before, after));
    // and back the other way: the other belt
    first = -1;
    nav.route(fi, to, nav.field(fi, from), pen, first);
    bool back2 = first >= 0 && nav.portals[first].link >= 0 && nav.links[nav.portals[first].link].kind == 3;
    CHECK_MSG(back2, "the way back takes the other belt");
    // one belt only: the way back is walked
    for (auto& it : t.floors[fi].items) if (it.id == id) it.staff = 1;
    TermNav& nav1 = navFor(t);
    pen.assign(nav1.portals.size(), 0);
    first = -1;
    float back1 = nav1.route(fi, to, nav1.field(fi, from), pen, first);
    bool walked = first < 0 || nav1.portals[first].link < 0 || nav1.links[nav1.portals[first].link].kind != 3;
    CHECK_MSG(walked, "a one-way walkway is not taken against its direction");
    printf("\n        180 m along the pier: %.0f walking, %.0f with the walkway (against a one-way belt: %.0f)", before, after, back1);
}

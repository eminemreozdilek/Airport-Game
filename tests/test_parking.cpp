// test_parking.cpp - the vehicle park: its whole area is used, and the vehicles get out on every side
// that touches an apron or a service road.
#include "kit.h"
#include "sim.h"
#include "test.h"
#include "tut2.h"
#include <set>

using namespace kit;

namespace {
std::vector<Vec2> rect(float x0, float y0, float x1, float y1) { return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; }
// no two bays share ground, every one lies inside the park
void tidy(const PolyArea& vp, const ParkLayout& l) {
    for (size_t i = 0; i < l.bays.size(); i++) {
        const ParkBay& a = l.bays[i];
        GroundBox ba{a.pos, {cosf(a.rot), sinf(a.rot)}, a.depth * 0.5f - 0.05f, kBayWidth * 0.5f - 0.05f};
        CHECK(pointInPoly(a.pos, vp.pts));
        for (size_t j = i + 1; j < l.bays.size(); j++) {
            const ParkBay& b = l.bays[j];
            GroundBox bb{b.pos, {cosf(b.rot), sinf(b.rot)}, b.depth * 0.5f - 0.05f, kBayWidth * 0.5f - 0.05f};
            CHECK(!boxesOverlap(ba, bb));
        }
    }
}
}  // namespace

// The player's own park: 140 by 215 m between two aprons. It used to be "full" with 80 vehicles.
TEST(parking_a_big_park_is_used_up_to_its_edges) {
    Airport ap;
    area(ap, EntType::Apron, rect(-190, 180, 0, 400));
    area(ap, EntType::Apron, rect(0, 180, 150, 475));
    int id = area(ap, EntType::VehiclePark, rect(5, 255, 145, 470), VP_GSE);
    const PolyArea& vp = *ap.findPoly(EntType::VehiclePark, id);
    const ParkLayout& l = parkLayout(ap, vp);
    tidy(vp, l);
    printf("   %d bays, %d sides with exits", (int)l.bays.size(), (int)l.exits.size());
    CHECK(l.bays.size() > 220);
    CHECK_EQ((int)l.exits.size(), 4);
    // no empty corner: there is a bay within 25 m of every one
    for (Vec2 c : vp.pts) {
        float d = 1e9f;
        for (auto& b : l.bays) d = std::min(d, dist(b.pos, c));
        CHECK(d < 25);
    }
}

// A park with aprons and roads on some of its sides: exits there, and nowhere else.
TEST(parking_exits_where_it_touches_an_apron_or_a_road) {
    Airport ap;
    area(ap, EntType::Apron, rect(0, 0, 100, 60));
    road(ap, {{104, 60}, {104, 120}});
    int id = area(ap, EntType::VehiclePark, rect(0, 60, 100, 110), VP_GSE);
    const PolyArea& vp = *ap.findPoly(EntType::VehiclePark, id);
    ParkLayout l = parkLayout(ap, vp);
    CHECK_EQ((int)l.exits.size(), 2);          // the apron below, the road on the right; grass on the other two
    tidy(vp, l);
    CHECK((int)l.bays.size() >= 40);
    // the road is taken away: that side closes, the bays are laid out again
    ap.roads.clear();
    CHECK_EQ((int)parkLayout(ap, vp).exits.size(), 1);
    // a park nobody can leave still has bays (vehicleReachProblem says what is wrong)
    ap.aprons.clear();
    CHECK_EQ((int)parkLayout(ap, vp).exits.size(), 0);
    CHECK(!parkLayout(ap, vp).bays.empty());
}

TEST(parking_odd_shapes_and_small_ones) {
    Airport ap;
    area(ap, EntType::Apron, rect(-100, -100, 200, 0));
    int tri = area(ap, EntType::VehiclePark, {{0, 0}, {90, 0}, {0, 70}}, VP_GSE);
    int tiny = area(ap, EntType::VehiclePark, rect(100, 0, 130, 12), VP_GSE);
    int slot = area(ap, EntType::VehiclePark, rect(140, 0, 190, 18), VP_GSE);
    for (int id : {tri, tiny, slot}) {
        const PolyArea& vp = *ap.findPoly(EntType::VehiclePark, id);
        const ParkLayout& l = parkLayout(ap, vp);
        tidy(vp, l);
        CHECK(!l.bays.empty());
    }
    const ParkLayout& l = parkLayout(ap, *ap.findPoly(EntType::VehiclePark, slot));
    CHECK_EQ((int)l.bays.size(), 12);   // no room for an aisle: one row, all of them straight onto the apron
    for (auto& b : l.bays) CHECK(b.way == 0 && sinf(b.rot) < -0.9f);
}

// The vehicles of a running airport use every side of their park.
TEST(parking_vehicles_leave_on_every_side) {
    Tut2 k = tutorial2();
    Sim sim;
    sim.newGame(60e6, true);
    sim.attach(&k.ap, "");
    sim.signBest(14);
    sim.setOpen(true);
    sim.speedIdx = 4;
    std::set<std::pair<int, int>> used;   // park, edge
    std::map<int, Vec2> was;
    for (int i = 0; i < 9000; i++) {
        sim.update(0.1f);
        for (size_t v = 0; v < sim.vehicles.size(); v++) {
            const SimVehicle& a = sim.vehicles[v];
            if (a.park < 0) continue;
            const PolyArea& vp = k.ap.vparks[a.park];
            bool now = pointInPoly(a.pos, vp.pts), before = was.count((int)v) && pointInPoly(was[(int)v], vp.pts);
            if (before && !now) {
                int best = 0;
                float d = 1e9f;
                for (size_t e = 0; e < vp.pts.size(); e++) {
                    float x = distPointSeg(was[(int)v], vp.pts[e], vp.pts[(e + 1) % vp.pts.size()]);
                    if (x < d) { d = x; best = (int)e; }
                }
                used.insert({a.park, best});
            }
            was[(int)v] = a.pos;
        }
    }
    int sides = 0, parks = 0;
    for (auto& v : k.ap.vparks) if (!isDepot(v.kind)) { parks++; sides += (int)parkLayout(k.ap, v).exits.size(); }
    printf("   %d parks with %d open sides, vehicles left on %d of them; %d handled", parks, sides, (int)used.size(), sim.handled);
    CHECK((int)used.size() >= parks);
    CHECK_EQ(sim.offroad, 0);
    CHECK(sim.handled > 10);
}
